#!/usr/bin/env python3
"""Rebuild the public tip QR. Requires: python3 -m pip install 'qrcode[pil]'."""
from pathlib import Path
import qrcode

URL = "https://paypal.me/wgltony"
ROOT = Path(__file__).resolve().parent.parent

def main():
    qr = qrcode.QRCode(error_correction=qrcode.constants.ERROR_CORRECT_M, box_size=10, border=4)
    qr.add_data(URL)
    qr.make(fit=True)
    out = ROOT / "docs/images/paypal-tip.png"
    out.parent.mkdir(parents=True, exist_ok=True)
    qr.make_image(fill_color="black", back_color="white").save(out)
    print(f"Generated docs/images/paypal-tip.png → {URL}")

if __name__ == "__main__":
    main()
