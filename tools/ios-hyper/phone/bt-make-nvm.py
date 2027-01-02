#!/usr/bin/env python3
"""
Popsicle's Bluetooth NVM exactly as the iOS 16.5 kernel (hakios.bt.c step_firmware, bt_cal=1, no bt_baud) sent it,
so that the iOS 27 driver (drivers/board/bt_uart.c, which sends its nvm file "as it is") gives the chip the same bytes:

  1. gngbtnv20.b3e (board 0x3e; the chip itself reports board id 0)
  2. tag 17 (HCI): byte 0 bit 7 (in-band sleep) cleared, byte 1 (UART speed code) = 0 (115200)
  3. tag 27 (deep sleep): byte 0 bit 0 cleared
  4. every tag except tag 1 of gngbcscal20.bin, then of bt_calibration.bin, appended; the TLV length word fixed

The 16.5 log (logs/cdg2.log) says: tag 17 "15 11 22" -> speed 0x11 -> 0, IBS off; tag 27 01 -> off; gngbcscal20.bin
2 tags / 664 bytes (14933); bt_calibration.bin 11 tags / 4678 bytes (19611); 81 segments. This script checks those.

usage: python3 -I make-nvm.py FW_DIR OUT_FILE
"""
from pathlib import Path
import re
import sys


def tags(buf, start, end):
    i = start
    while i + 12 <= end:
        tag = buf[i] | buf[i + 1] << 8
        length = buf[i + 2] | buf[i + 3] << 8
        if i + 12 + length > end:
            break
        yield i, tag, length
        i += 12 + length


def checked_tags(buf):
    if len(buf) < 4 or buf[0] != 2 or int.from_bytes(buf[1:4], 'little') != len(buf) - 4:
        sys.exit('invalid Bluetooth NVM header')
    entries = {}
    end = 4
    for offset, tag, length in tags(buf, 4, len(buf)):
        if tag in entries or not length:
            sys.exit('duplicate or empty Bluetooth NVM tag')
        entries[tag] = (offset + 12, length)
        end = offset + 12 + length
    if end != len(buf) or not entries:
        sys.exit('incomplete Bluetooth NVM')
    return entries


def fairlady(pull, out):
    """Brahma's default NVM already contains BCS tags 292/293. Only
    add this handset's calibration. Tag 2 is in HCI byte order."""
    def address(name):
        value = (pull / name).read_bytes().strip()
        if not re.fullmatch(rb'(?:[0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}', value):
            sys.exit('missing PLZ110 Bluetooth address')
        return bytes.fromhex(value.replace(b':', b'').decode())

    controller = address('bluetooth.controller')
    if controller != address('bluetooth.address')[::-1] or len(set(controller)) == 1 or \
            controller == bytes.fromhex('000000000002'):
        sys.exit('PLZ110 controller and Android addresses disagree or are placeholders')
    nvm = bytearray((pull / 'vendor/bt_firmware/image/brhbtnv20.bin').read_bytes())
    cal = (pull / 'data/vendor/bluetooth/calibration.bin').read_bytes()
    base, extra = checked_tags(nvm), checked_tags(cal)
    if not {2, 17, 27, 292, 293} <= base.keys() or base[2][1] != 6 or base[17][1] < 3 or base[27][1] < 1:
        sys.exit('unexpected C.25 Brahma NVM')
    if extra.keys() != {227, 268, 269, 270, 271, 272, 273, 274, 275, 276, 286} or base.keys() & extra.keys():
        sys.exit('unexpected PLZ110 radio calibration')
    tag2, hci, sleep = (base[tag][0] for tag in (2, 17, 27))
    nvm[tag2:tag2 + 6] = controller
    nvm[hci] &= 0x7f
    nvm[hci + 1] = 0  # 115200 until the UART driver selects its negotiated speed
    nvm[sleep] &= 0xfe
    nvm.extend(cal[4:])
    if len(nvm) > 32768:
        sys.exit('Bluetooth NVM exceeds the UART driver buffer')
    nvm[1:4] = (len(nvm) - 4).to_bytes(3, 'little')
    checked_tags(nvm)
    with out.open('xb') as stream:
        out.chmod(0o600)
        stream.write(nvm)


def main():
    if len(sys.argv) == 4 and sys.argv[1] == '--fairlady':
        return fairlady(Path(sys.argv[2]), Path(sys.argv[3]))
    src, out = sys.argv[1], sys.argv[2]
    nvm = bytearray(open(f'{src}/gngbtnv20.b3e', 'rb').read())
    assert nvm[0] == 2, 'not a type-2 TLV'
    length = nvm[1] | nvm[2] << 8 | nvm[3] << 16
    for i, tag, n in tags(nvm, 4, min(4 + length, len(nvm))):
        if tag == 17 and n >= 3:
            print(f'tag 17: {nvm[i + 12]:02x} {nvm[i + 13]:02x} {nvm[i + 14]:02x} -> IBS off, speed 0')
            nvm[i + 12] &= 0x7f
            nvm[i + 13] = 0
        elif tag == 27 and n >= 1:
            print(f'tag 27: {nvm[i + 12]:02x} -> deep sleep off')
            nvm[i + 12] &= 0xfe
    size = len(nvm)
    for name in ('gngbcscal20.bin', 'bt_calibration.bin'):
        c = open(f'{src}/{name}', 'rb').read()
        assert c[0] == 2, f'{name}: not a type-2 TLV'
        clen = c[1] | c[2] << 8 | c[3] << 16
        added = count = 0
        for i, tag, n in tags(c, 4, min(4 + clen, len(c))):
            if tag != 1:
                nvm += c[i:i + 12 + n]
                added += 12 + n
                count += 1
        size = len(nvm)
        nvm[1:4] = (size - 4).to_bytes(3, 'little')
        print(f'{name}: {count} tags, {added} bytes appended (now {size})')
    # (the developer's phone gave 19611 bytes; another phone's own calibration may be another size)
    if size != 19611:
        print(f'{out}: {size} bytes (the developer\'s phone: 19611): this phone\'s own calibration')
    open(out, 'wb').write(nvm)
    print(f'{out}: {size} bytes, {(size + 242) // 243} segments')


if __name__ == '__main__':
    main()
