//! Inspect single-question DNS on packets the kernel already classified as port 53.
//! No TCP stream reassembly: ambiguous/incomplete questions must pass unmodified.
fn word(data: &[u8], at: usize) -> Option<usize> {
    Some(u16::from_be_bytes(data.get(at..at + 2)?.try_into().ok()?) as usize)
}
fn transport(ip: &[u8]) -> Option<(u8, &[u8])> {
    match ip.first()? >> 4 {
        4 => {
            let offset = usize::from(ip[0] & 15) * 4;
            if offset < 20 || word(ip, 6)? & 0x3fff != 0 {
                return None;
            }
            Some((*ip.get(9)?, ip.get(offset..word(ip, 2)?)?))
        }
        6 => {
            let mut next = *ip.get(6)?;
            let mut data = ip.get(40..40 + word(ip, 4)?)?;
            for _ in 0..8 {
                let len = match next {
                    0 | 43 | 60 => (usize::from(*data.get(1)?) + 1) * 8,
                    44 if word(data, 2)? == 0 => 8,
                    _ => return Some((next, data)),
                };
                next = data[0];
                data = data.get(len..)?;
            }
            None
        }
        _ => None,
    }
}
fn question(data: &[u8]) -> Option<String> {
    if word(data, 2)? & 0xf800 != 0 || word(data, 4)? != 1 {
        return None;
    }
    let mut name = String::new();
    let mut i = 12;
    loop {
        let n = usize::from(*data.get(i)?);
        i += 1;
        if n == 0 {
            break;
        }
        if n > 63 || i + n > 266 {
            return None;
        }
        let label = data.get(i..i + n)?;
        if !label
            .iter()
            .all(|b| b.is_ascii_alphanumeric() || matches!(b, b'-' | b'_'))
        {
            return None;
        }
        if !name.is_empty() {
            name.push('.');
        }
        name.push_str(std::str::from_utf8(label).ok()?);
        i += n;
    }
    if word(data, i + 2)? != 1 || name.is_empty() || name.len() > 253 {
        return None;
    }
    name.make_ascii_lowercase();
    Some(name)
}

pub(super) fn blocked(ip: &[u8], mut decide: impl FnMut(&str) -> bool) -> bool {
    let Some((proto, segment)) = transport(ip) else {
        return false;
    };
    if word(segment, 2) != Some(53) {
        return false;
    }
    if proto == 17 {
        return word(segment, 4)
            .and_then(|n| segment.get(8..n))
            .and_then(question)
            .is_some_and(|name| decide(&name));
    }
    if proto != 6 || segment.len() < 20 {
        return false;
    }
    let start = usize::from(segment[12] >> 4) * 4;
    if start < 20 {
        return false;
    }
    let mut rest = segment.get(start..).unwrap_or_default();
    while let Some(n) = word(rest, 0) {
        let Some(frame) = rest.get(2..2 + n) else {
            break;
        };
        let Some(name) = question(frame) else { break };
        if decide(&name) {
            return true;
        }
        rest = &rest[2 + n..];
    }
    false
}

#[cfg(test)]
mod tests {
    use super::*;
    const Q: &[u8] = b"\x00\x01\x01\x00\x00\x01\0\0\0\0\0\0\x03AdS\x07Example\x03org\0\0\x1c\0\x01";
    #[test]
    fn udp6_extension_and_tcp4_pipeline() {
        let mut ip = vec![0u8; 56];
        ip[0] = 96;
        ip[5] = (Q.len() + 16) as u8;
        ip[40] = 17;
        ip[51] = 53;
        ip[53] = (Q.len() + 8) as u8;
        ip.extend(Q);
        assert!(blocked(&ip, |n| n == "ads.example.org"));
        for i in 0..ip.len() {
            assert!(!blocked(&ip[..i], |_| true));
        }
        ip[68] = 0xc0;
        assert!(!blocked(&ip, |_| true));
        let mut tcp = vec![0; 40];
        tcp[0] = 69;
        tcp[9] = 6;
        tcp[23] = 53;
        tcp[32] = 80;
        for _ in 0..2 {
            tcp.extend([0, Q.len() as u8]);
            tcp.extend(Q);
        }
        tcp[3] = tcp.len() as u8;
        let mut count = 0;
        assert!(blocked(&tcp, |_| {
            count += 1;
            count == 2
        }));
        tcp[6] = 32;
        assert!(!blocked(&tcp, |_| true));
        let mut reply = Q.to_vec();
        reply[2] = 0x81;
        assert!(question(&reply).is_none());
        reply[2] = 0;
        reply[12] = b'.';
        assert!(question(&reply).is_none());
    }
}
