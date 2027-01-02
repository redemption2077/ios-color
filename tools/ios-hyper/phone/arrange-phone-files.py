#!/usr/bin/env python3
"""arrange-phone-files.py PULLED OUT: what pull-phone.sh copied off the phone (a tree with the phone's own paths) laid out
the way the build reads it. Reads PULLED only; writes only OUT. BOARD=NAME (environment): the phone, popsicle (the
default), pandora or fairlady; BOARD below is that name.

  OUT/fw/              the small image's firmware (repository's firmware/BOARD/fw): Wi-Fi + its TME-L patch, the
                       Wi-Fi address, the GPU's, Bluetooth's patch files and its settings made for this port (bt-make-nvm.py)
  OUT/fw-system/       the system image's /fw (darwin/tools/mkimage26.py MODEM_FW): the modem with its file systems,
                       the audio DSP, the IPA, Wi-Fi
  OUT/sensors/         the sensor hub's files (components/sensors/mkpack.py SRC) and OUT/sensors.pack
  OUT/uefi/Binaries/BOARD/     the phone's UEFI drivers (uefi-extract.py) with this port's patches (uefi-port-patches.py,
                       uefi-patch-pmic.py, uefi-patch-tz.py; needs BINARIES=Mu-Silicium's Binaries, for OnePlus' patches)
  OUT/uefi/BOARD.dtb           the phone's device tree (uefi/BOARDPkg/FdtBlob)
  OUT/boot_a-vbmeta.bin        HyperOS boot partition's verification block (tools/ios-hyper/mkavbfooter.py --stock-vbmeta)
  OUT/audio/           the audio DSP's graphs for the kernel (drivers/board/sm8850_adsp_{graph,graph_rec,voice}.h) and
                       the call's voice calibration (voice-cal.bin: root26-darwin.sh VOICE_CAL)

The output contains the OEM's and Qualcomm's files, and some of it is this phone's own (calibration, Wi-Fi address, modem file
systems): it stays on this computer and is never part of the repository.
"""
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, '../../..'))
BOARD = os.environ.get('BOARD') or 'popsicle'
if BOARD not in ('popsicle', 'pandora', 'fairlady'):
    sys.exit(f'arrange-phone-files: unsupported board {BOARD}')


def check_device(root):
    """pull-phone.sh writes the phone's ro.product.device into ROOT/device: the build's BOARD must be that phone"""
    f = os.path.join(root, 'device')
    if os.path.isfile(f):
        device = open(f).read().strip()
        if device != BOARD:
            sys.exit(f'arrange-phone-files: {root} is from a {device}, the build is for BOARD={BOARD}')


def die(msg):
    sys.exit('arrange-phone-files: ' + msg)


class Pulled:
    def __init__(self, root):
        self.root = root

    def path(self, rel):
        return os.path.join(self.root, rel.lstrip('/'))

    def need(self, rel):
        p = self.path(rel)
        if not os.path.isfile(p) or os.path.islink(p):
            die(f'no {rel} in {self.root} (pull-phone.sh copies it)')
        return p

    def slot(self, name):
        """partition NAME of the slot HyperOS ran from, the only one pull-phone.sh copies: NAME_a.img or NAME_b.img"""
        there = [f'partitions/{name}_{s}.img' for s in 'ab' if os.path.isfile(self.path(f'partitions/{name}_{s}.img'))]
        if len(there) != 1:
            die(f'{"both" if there else "neither"} {name}_a.img and {name}_b.img in {self.root}/partitions: copy the phone '
                'again (pull-phone.sh) into a new folder')
        return self.need(there[0])

    def find(self, name, under=('vendor', 'odm')):
        """the one file NAME in the pulled trees UNDER (links left out)"""
        hits = []
        for top in under:
            for d, _, files in os.walk(self.path(top)):
                if name in files and not os.path.islink(os.path.join(d, name)):
                    hits.append(os.path.join(d, name))
        if not hits:
            die(f'no {name} under {", ".join(under)} of {self.root}')
        if len({hashlib.sha1(open(h, 'rb').read()).hexdigest() for h in hits}) > 1:
            die(f'{name}: {len(hits)} different files: {hits}')
        return hits[0]

    def peach(self):
        """the Wi-Fi chip's firmware folder: a folder named peach with amss20.bin in it"""
        for d, dirs, files in os.walk(self.path('vendor')):
            if os.path.basename(d) == 'peach' and 'amss20.bin' in files:
                return d
        die('no peach/ firmware folder (with amss20.bin) under vendor/')


def copy(src, dst):
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    shutil.copyfile(src, dst)
    os.chmod(dst, 0o644)


def fairlady_peach(p, out, running):
    # The IP blocks match SM8850, but ColorOS connects the antenna switch
    # to L8B, shares S7F with UFS, and provides its board file from ODM.
    radio = '/soc/qcom,cnss-peach@b0000000'
    pcie = '/soc/pcie@1c00000'
    l8b = '/soc/rsc@18900000/drv@2/rpmh-regulator-l8b-e0'
    tlmm = running.cells('/soc/pinctrl@f000000', 'phandle')
    smmu = running.cells('/soc/apps-smmu@15000000', 'phandle')
    s7f = running.cells('/soc/ufshc@1d84000', 'qcom,vccq-parent-supply')
    ant = running.cells(l8b + '/regulator-pmh0101-l8', 'phandle')
    if len(tlmm) != 1 or len(smmu) != 1 or len(ant) != 1 or len(s7f) != 1 or \
            running.prop(l8b, 'qcom,resource-name') != b'L8B_E0\0':
        die('missing C.25 Peach power or PCIe wiring')
    for path, name, expected in (
        (radio, 'supported-ids', [0x110e]),
        (radio, 'wlan-en-gpio', tlmm + [16, 0]),
        (radio, 'qcom,sw-ctrl-gpio', tlmm + [18, 0]),
        (radio, 'qcom,wlan-sw-ctrl-gpio', tlmm + [19, 0]),
        (radio, 'wlan-host-sol-gpio', tlmm + [204, 0]),
        (radio, 'wlan-dev-sol-gpio', tlmm + [205, 0]),
        (radio, 'vdd-wlan-ant-share-supply', ant),
        (radio, 'vdd-wlan-rfa2-supply', s7f),
        (pcie, 'perst-gpio', tlmm + [102, 0]),
        (pcie, 'iommu-map', [0, *smmu, 0x1400, 1, 0x100, *smmu, 0x1401, 1]),
        ('/soc/cnss_audio_iommu_group0', 'qcom,iommu-geometry', [0, 0x18000000, 0, 0x98010000]),
    ):
        if running.cells(path, name) != expected:
            die(f'PLZ110: unexpected {path} {name}')
    info = Path(p.need('wlan0.permanent')).read_bytes().strip()
    if not re.fullmatch(rb'Permanent address: (?:[0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}', info):
        die('C.25 did not return a permanent Wi-Fi address')
    mac = bytes.fromhex(info.split()[-1].replace(b':', b'').decode())
    if mac[0] & 3 or not any(mac) or mac == bytes.fromhex('2025ccacd0c9'):
        die('unexpected permanent Wi-Fi address')
    fw = out / 'fw'
    for src, target in (('bdwlan.elf', 'bd_fairlady.elf'), ('regdb.bin', 'regdb_fairlady.bin')):
        copy(p.need('odm/etc/wifi/peach/' + src), fw / target)
    with (fw / 'wlan_mac.bin').open('xb') as f:
        os.fchmod(f.fileno(), 0o600)
        f.write(b'wlan0=' + mac.hex().encode() + b'\n')
    if os.path.exists(p.path('wlan0.country')):
        cc = Path(p.need('wlan0.country')).read_bytes().strip()
        if re.fullmatch(rb'Wifi Country Code = [A-Z]{2}', cc):
            (fw / 'wlan_country').write_bytes(cc[-2:])


def fairlady_brahma(p, out, running, hashes):
    # The 15T wires ttyHS0 to SE18. serial0 in /aliases is not the BT UART.
    uart = '/soc/qcom,qupv3_3_geni_se@19c0000/qcom,qup_uart@1994000'
    tlmm = '/soc/pinctrl@f000000'
    pmh = '/soc/arbiter@c400000/spmi@c437000/pmh0104@9/pinctrl@8800'
    radio = '/soc/wcn786x'
    rsc = '/soc/rsc@18900000/drv@2'
    active = []
    for i, (name, bias) in enumerate((('cts', 'disable'), ('rts', 'pull-down'), ('tx', 'pull-up'), ('rx_active', 'disable'))):
        node = tlmm + '/qupv3_se18_4uart_pins/qupv3_se18_' + name
        if running.prop(node + '/mux', 'pins') != f'gpio{24+i}\0'.encode() or \
                running.prop(node + '/mux', 'function') != f'qup3_se5_l{i}\0'.encode() or \
                running.cells(node + '/config', 'drive-strength') != [2] or \
                running.prop(node + '/config', 'bias-' + bias) is None:
            die('unexpected C.25 Bluetooth UART pin')
        active += running.cells(node, 'phandle')
    if len(active) != 4 or running.cells(uart, 'pinctrl-1') != active or \
            running.prop(uart, 'status') not in (b'ok\0', b'okay\0') or \
            running.prop(radio, 'compatible') != b'qcom,wcn786x\0' or \
            running.cells(radio, 'qcom,bt-reset-gpio') != running.cells(pmh, 'phandle') + [5, 0] or \
            running.cells(radio, 'qcom,wl-reset-gpio') != running.cells(tlmm, 'phandle') + [16, 0] or \
            running.cells(radio, 'qcom,bt-sw-ctrl-gpio') != running.cells(tlmm, 'phandle') + [18, 0] or \
            running.cells('/reserved-memory/aop_cmd_db_region@81c60000', 'reg') != [0, 0x81c60000, 0, 0x20000] or \
            running.cells(rsc, 'qcom,tcs-offset') != [0xd00]:
        die('unexpected C.25 Bluetooth wiring')
    for name, rail, regulator in (
        ('18-aon', 'l2g-e0', 'pmh0110-g-l2'), ('12-io', 'l3g-e0', 'pmh0110-g-l3'),
        ('-wlan-aon', 's1j-e1', 'pmh0104-s1'), ('-dig', 's2j-e1', 'pmh0104-s2'),
        ('-aon', 's2j-e1', 'pmh0104-s2'), ('-rfa0p75', 's2j-e1', 'pmh0104-s2'),
        ('-rfa1p8', 's8f-e0', 'pmh0110-f-s8'), ('-rfa1p25', 's7f-e0', 'pmh0110-f-s7'),
    ):
        resource = f'{rsc}/rpmh-regulator-{rail}'
        ph = running.cells(f'{resource}/regulator-{regulator}', 'phandle')
        if len(ph) != 1 or running.cells(radio, f'qcom,bt-vdd{name}-supply') != ph or \
                running.prop(resource, 'qcom,resource-name') != rail.upper().replace('-', '_').encode() + b'\0':
            die(f'unexpected C.25 Bluetooth supply {rail}')
    # Both factory TLVs carry the same code as the C.25 MBN load segments.
    fw = out / 'fw'
    for name, digest in hashes.items():
        src = Path(p.need('vendor/bt_firmware/image/' + name))
        if hashlib.sha256(src.read_bytes()).hexdigest() != digest:
            die(f'unexpected C.25 {name}')
        if name != 'brhbtnv20.bin':
            copy(src, fw / name)
    for name in ('bluetooth.controller', 'bluetooth.address', 'data/vendor/bluetooth/calibration.bin'):
        p.need(name)
    subprocess.run([sys.executable, '-I', os.path.join(HERE, 'bt-make-nvm.py'), '--fairlady',
                    p.root, fw / 'brhbtnv20.bin'], check=True)


def fairlady(p, out):
    """C.25 keeps the DTB collection in vendor_boot. The running FDT
    includes Android's reservations and is only a check, never boot input."""
    helpers = Path(HERE).parent / 'fairlady'
    sys.path.insert(0, str(helpers))
    from dt import Tree, vendor_dtbs
    pins = json.loads((helpers / 'c25.json').read_text())
    if Path(p.need('device')).read_text().strip() != 'fairlady':
        die('no fairlady device record')
    src = Path(p.need('SOURCE.txt')).read_text().split()
    if len(src) != 3 or src[:2] != ['PLZ110', 'PLZ110_11.C.25_1250_202612042338'] or src[2] not in ('_a', '_b'):
        die('expected PLZ110 C.25 and one active slot')
    parts = {}
    for name in ('boot', 'vendor_boot', 'dtbo', 'uefi'):
        f = parts[name] = Path(p.slot(name))
        spec = pins['partitions'][name]
        if f.stem != name + src[2] or f.stat().st_size != (5242880 if name == 'uefi' else spec['bytes']):
            die(f'{f}: wrong slot or partition size')
        with f.open('rb') as stream:
            # OTA uefi.img ends at the last payload block. The LU has zero padding.
            if hashlib.sha256(stream.read(spec['bytes'])).hexdigest() != spec['sha256'] or any(stream.read()):
                die(f'{f}: does not match C.25')
    out = Path(out)
    for name, sha in pins['gpu'].items():
        f = Path(p.need('vendor/firmware/' + name))
        if hashlib.sha256(f.read_bytes()).hexdigest() != sha:
            die(f'{f}: GPU firmware does not match C.25')
        copy(f, out / 'fw' / name)
    system = out / 'fw-system'
    image = Path(p.path('vendor/firmware_mnt/image'))
    for name in ('adsp.mdt', 'adsp_dtb.mdt', 'modem.mdt', 'modem_dtb.mdt', 'ipa_fws.mdt', 'fw_ipa_gsi_5.5_p.elf'):
        p.need('vendor/firmware_mnt/image/' + name)
    for f in image.rglob('*'):
        if f.is_symlink() or not f.is_file():
            continue
        if f.parent == image and f.name.startswith(('modem.', 'modem_dtb.', 'adsp.', 'adsp_dtb.', 'ipa_fws.', 'fw_ipa_gsi_')):
            copy(f, system / f.name)
        elif f.parts[len(image.parts)] in ('modem_oem', 'modem_pr', 'kaanapali'):
            copy(f, system / 'image' / f.relative_to(image))
    for name in ('amss20.bin', 'phy_ucode20.elf', 'aux_ucode20.elf', 'qdss_trace_config_v2.cfg'):
        copy(p.need('vendor/firmware_mnt/image/peach/' + name), system / name)
    copy(p.need('vendor/firmware_mnt/image/tmel_peach_20.elf'), system / 'tmel_peach_20.elf')
    for name in ('bdwlan.elf', 'regdb.bin'):
        copy(p.need('odm/etc/wifi/peach/' + name), system / name)
    live = p.need('sys/firmware/fdt')
    running = Tree(Path(live).read_bytes())
    action = '/soc/gpio-hall-sensor/oplus-magic-buttom'
    if running.cells(action, 'gpios') != running.cells('/soc/pinctrl@f000000', 'phandle') + [97, 1] or \
            running.cells(action, 'linux,code') != [735] or running.cells(action, 'debounce-interval') != [32]:
        die('expected C.25 left key on GPIO 97')
    arb = '/soc/arbiter@c400000'
    rtc = arb + '/spmi@c426000/pmk8850@0/rtc@6100'
    if running.cells(rtc, 'reg') != [0x6100, 0x6200] or running.prop(rtc, 'reg-names') != b'rtc\0alarm\0':
        die('unexpected C.25 RTC and alarm registers')
    if os.path.exists(p.path('rtc.sample')):
        sample = Path(p.need('rtc.sample')).read_text().split()
        if len(sample) != 3 or not all(re.fullmatch('[0-9]{1,10}', s) for s in sample):
            die('invalid ColorOS RTC sample')
        before, counter, after = map(int, sample)
        if not 1704067200 <= before <= after < 4102444800 or after - before > 1 or counter > before:
            die('inconsistent ColorOS wall time or RTC sample')
        (out / 'fw/rtc-offset').write_text(f'{before - counter}\n')
    bus1 = arb + '/spmi@c437000'
    motor = bus1 + '/qcom,pmih010x@7/qcom,hv-haptics@f000'
    if running.cells(arb, 'reg')[4:8] != [0, 0xc900000, 0, 0x400000] or \
            running.cells(bus1, 'reg')[-4:] != [0, 0xc43b000, 0, 0x8000] or \
            running.prop(motor, 'compatible') != b'qcom,hv-haptics\0' or \
            running.cells(motor, 'reg') != [0xf000, 0xf100, 0xf200]:
        die('unexpected C.25 PMIH010x wiring')
    for prop, value in (('vibrator-type', 809), ('vmax-mv', 1260), ('lra-period-us', 5882),
                        ('autores-en-delay-cycles', 20), ('autores-error-window', 1), ('brake-mode', 0)):
        if running.cells(motor, 'qcom,' + prop) != [value]:
            die(f'unexpected C.25 actuator {prop}')
    if os.path.exists(p.path('wlan0.permanent')):
        fairlady_peach(p, out, running)
    if os.path.exists(p.path('bluetooth.controller')):
        fairlady_brahma(p, out, running, pins['bluetooth'])
    if os.path.exists(p.path('gauge')):
        bus = '/soc/qcom,qupv3_3_geni_se@19c0000/i2c@1980000'
        fg = bus + '/bq27541-battery@55'
        pins = '/soc/pinctrl@f000000/qupv3_se13_i2c_pins/qupv3_se13_i2c_'
        active = []
        for lane, (line, gpio) in enumerate((('sda', 64), ('scl', 65))):
            node = pins + line + '_active_oplus'
            if running.prop(node + '/mux', 'pins') != f'gpio{gpio}\0'.encode() or \
                    running.prop(node + '/mux', 'function') != f'qup3_se0_l{lane}\0'.encode() or \
                    running.cells(node + '/config', 'drive-strength') != [2] or \
                    running.prop(node + '/config', 'bias-disable') is None:
                die('unexpected C.25 gauge wiring')
            active += running.cells(node, 'phandle')
        if Path(p.need('gauge')).read_text().strip() != 'nfg8011b' or \
                running.cells(fg, 'reg') != [0x55] or running.prop(fg, 'oplus,batt_nfg8011b') is None or \
                running.prop(bus, 'status') not in (b'ok\0', b'okay\0') or \
                running.cells(bus, 'pinctrl-0') != active or len(active) != 2 or \
                running.cells(bus, 'qcom,clk-freq-out') != [100000] or \
                running.prop('/aliases', 'i2c13') != bus.encode() + b'\0':
            die('expected C.25 NFG8011B on SE13')
        (out / 'gauge').write_text('nfg8011b\n')
    if running.cells('/soc/qcom,kgsl-3d0@3d00000', 'qcom,chipid') != [0x44050a01]:
        die('expected Adreno 840v2')
    # Mu's SM8850 PlatformSecLib preserves the display domains while
    # handing UFS to UFSDxe. Confirm both sides on the live device.
    smmu = '/soc/apps-smmu@15000000'
    owner = running.cells(smmu, 'phandle')
    if len(owner) != 1 or running.cells(smmu, 'reg') != [0, 0x15000000, 0, 0x100000]:
        die('unexpected PLZ110 APPS SMMU')
    for path, stream, mask in (('qcom,smmu_sde_unsec_cb', 0x800, 2),
                               ('qcom,smmu_sde_sec_cb', 0x801, 0),
                               ('ufshc@1d84000', 0x60, 0)):
        if running.cells('/soc/' + path, 'iommus') != owner + [stream, mask]:
            die(f'PLZ110: unexpected SMMU stream for {path}')
    cpu = [0, 0x100, 0x200, 0x300, 0x400, 0x500, 0x10000, 0x10100]
    if any(running.cells('/cpus/cpu@%x' % c, 'reg') != [0, c] for c in cpu):
        die('unexpected C.25 CPU topology')
    d = out / 'uefi'
    d.mkdir()
    # C.25 25821 uses tree 8. ABL supplies the live fixups and overlay 4.
    # The entire collection plus Mu would overlap the bundle at 8 MiB.
    trees = vendor_dtbs(parts['vendor_boot'])
    if len(trees) != 14:
        die('unexpected C.25 vendor DTB set')
    (d / 'fairlady.dtb').write_bytes(trees[8].data)
    subprocess.run([sys.executable, '-I', os.path.join(HERE, 'uefi-extract.py'), parts['uefi'],
                    d / 'Binaries/fairlady'], check=True)
    copy(live, d / 'fairlady-live.dtb')
    boot_footer(p, out)
    copy(p.need('SOURCE.txt'), out / 'SOURCE.txt')
    print(f'PLZ110 {src[2]}: C.25 DTBs, original UEFI drivers and Gen8 firmware')


def main():
    if len(sys.argv) != 3:
        die('usage: arrange-phone-files.py PULLED OUT')
    p, out = Pulled(sys.argv[1]), sys.argv[2]
    check_device(p.root)
    if os.path.exists(out):
        die(f'{out} exists: give a new folder')
    if BOARD == 'fairlady':
        return fairlady(p, out)
    image = p.path('vendor/firmware_mnt/image')
    modem = p.path('vendor/modem_firmware/image')
    bt = p.path('vendor/bt_firmware/image')
    for d in (image, modem, bt):
        if not os.path.isdir(d):
            die(f'no {os.path.relpath(d, p.root)} in {p.root} (pull-phone.sh copies it)')
    peach = p.peach()
    # the radio's board data by Xiaomi's project: popsicle P2, pandora Q200 (the kernel asks for the same name: board.c
    # hakios_peach_board_file)
    board_data = {'popsicle': 'bd_p2.elf', 'pandora': 'bd_q200.elf'}[BOARD]
    wifi = ['amss20.bin', 'aux_ucode20.elf', board_data, 'bdwlan.elf', 'phy_ucode20.elf', 'qdss_trace_config_v2.cfg',
            'regdb_xiaomi.bin']
    wlan_mac = p.find('wlan_mac.bin', under=('mnt/vendor/persist',))

    # --- the small image's firmware
    fw = os.path.join(out, 'fw')
    for n in wifi:
        copy(os.path.join(peach, n), os.path.join(fw, n))
    copy(p.find('tmel_peach_20.elf'), os.path.join(fw, 'tmel_peach_20.elf'))
    copy(wlan_mac, os.path.join(fw, 'wlan_mac.bin'))
    for n in ('gen80200_gmu.bin', 'gen80200_sqe.fw', 'gen80200_aqe.fw'):
        copy(p.need('vendor/firmware/' + n), os.path.join(fw, n))
    # (Xiaomi's signed zap in /odm: /vendor's gen80900_zap.mbn is refused by TrustZone)
    copy(p.need('odm/firmware/gen80200_zap.mbn'), os.path.join(fw, 'gen80200_zap.mbn'))
    # (the telephoto lens chip's firmware, for the kernel: tools/mk-tele-ois-fw.py; not there: that lens does not focus)
    tele = 'popsicle_ofilm_s5kgn8_bu24631_tele_i_ois.'
    parts = [tele + e for e in ('prog', 'coeff', 'mem', 'pher', 'afcoeff')]
    if all(os.path.isfile(p.path('odm/firmware/' + n)) for n in parts):
        for n in parts:
            copy(p.need('odm/firmware/' + n), os.path.join(out, 'tele-ois', n))
    for n in ('gngbtfw20.tlv', 'gngperifw20.tlv', 'gngperinv20.bin'):
        copy(os.path.join(bt, n), os.path.join(fw, n))
    nvm = os.path.join(out, 'bt-nvm')
    # (popsicle's NVM is board 0x3e; pandora's Android pick is not known yet -- both phones ship the same set, b3e among
    # them. BT_NVM=gngbtnv20.bNN picks another; it is put where bt-make-nvm.py reads it)
    bt_nvm = os.environ.get('BT_NVM') or 'gngbtnv20.b3e'
    if BOARD != 'popsicle' and 'BT_NVM' not in os.environ:
        print(f'arrange: {BOARD}: Bluetooth NVM {bt_nvm} (popsicle\'s; BT_NVM=... for another)')
    copy(os.path.join(bt, bt_nvm), os.path.join(nvm, 'gngbtnv20.b3e'))
    copy(os.path.join(bt, 'gngbcscal20.bin'), os.path.join(nvm, 'gngbcscal20.bin'))
    copy(p.need('data/vendor/bluetooth/calibration.bin'), os.path.join(nvm, 'bt_calibration.bin'))
    subprocess.run([sys.executable, '-I', os.path.join(HERE, 'bt-make-nvm.py'), nvm, os.path.join(fw, 'gngbtnv20.p3e')],
                   check=True, stdout=subprocess.DEVNULL)
    shutil.rmtree(nvm)

    # --- the system image's /fw
    sfw = os.path.join(out, 'fw-system')
    for n in sorted(os.listdir(image)):
        if n.startswith(('adsp.', 'adsp_dtb.', 'ipa_fws.')):
            copy(os.path.join(image, n), os.path.join(sfw, n))
    copy(p.find('fw_ipa_gsi_5.5_p.elf'), os.path.join(sfw, 'fw_ipa_gsi_5.5_p.elf'))
    for n in sorted(os.listdir(modem)):
        src = os.path.join(modem, n)
        if os.path.islink(src):
            continue
        if n.startswith(('modem.', 'modem_dtb.')):
            copy(src, os.path.join(sfw, n))
        elif os.path.isdir(src):
            for d, _, files in os.walk(src):
                for f in files:
                    if not os.path.islink(os.path.join(d, f)):
                        copy(os.path.join(d, f), os.path.join(sfw, 'image', os.path.relpath(os.path.join(d, f), modem)))
        else:
            copy(src, os.path.join(sfw, 'image', n))
    for n in ('modemst1', 'modemst2', 'fsg', 'fsc'):
        copy(p.need(f'partitions/{n}.img'), os.path.join(sfw, n + '.img'))
    for n in wifi:
        copy(os.path.join(peach, n), os.path.join(sfw, n))
    copy(p.find('tmel_peach_20.elf'), os.path.join(sfw, 'tmel_peach_20.elf'))
    copy(wlan_mac, os.path.join(sfw, 'wlan_mac.bin'))

    # --- the sensor hub's files, and their pack
    sen = os.path.join(out, 'sensors')
    for src, dst in (('odm/etc/sensors/config', 'odm-etc-sensors-config'), ('vendor/etc/sensors', 'vendor-etc-sensors'),
                     ('mnt/vendor/persist/sensors', 'persist/sensors')):
        if not os.path.isdir(p.path(src)):
            die(f'no {src} in {p.root} (pull-phone.sh copies it)')
        shutil.copytree(p.path(src), os.path.join(sen, dst), symlinks=False, ignore_dangling_symlinks=True)
    subprocess.run([sys.executable, '-I', os.path.join(REPO, 'components/sensors/mkpack.py'), sen,
                    os.path.join(out, 'sensors.pack')], check=True, stdout=subprocess.DEVNULL)

    # --- audio: the DSP's graphs for the kernel (speaker, microphone, calls) and the call's voice calibration, out of
    # Xiaomi's calibration database (tools/ios-hyper/audio: acdbopen.py, vcpmpack.py), with the keys HyperOS uses
    p.need('odm/etc/acdbdata/Mi/Mi_acdb_cal.acdb')
    aud, tools = os.path.join(out, 'audio'), os.path.join(REPO, 'tools/ios-hyper/audio')
    os.makedirs(aud)
    graphs = [('spk', None, ['0x45b4']),         # (module 0x45b4 left out: the open failed with it, 2026-10-31)
              ('rec', 'A3000000=A3000004,AB000000=1,AD000000=AD000200,B1000000=B1000001', []),
              ('vrx', 'A1000000=A1000010,A2000000=A2000004,AC000000=AC000005,AF000000=AF000001,B3000000=B3000001', []),
              ('vtx', 'A3000000=A3000004,AD000000=AD000009,B1000000=B1000007,B3000000=B3000001', [])]
    for name, gkv, drop in graphs:
        env = dict(os.environ)
        if gkv:
            env.update(HAKIOS_GRAPH=name, HAKIOS_GKV=gkv)
        r = subprocess.run([sys.executable, '-I', os.path.join(tools, 'acdbopen.py'), p.root, os.path.join(aud, name + '.h')] + drop,
                           env=env, capture_output=True, text=True)
        if r.returncode:
            die(f'the {name} audio graph did not come out of this phone\'s calibration database:\n{r.stdout}{r.stderr}')
    os.rename(os.path.join(aud, 'spk.h'), os.path.join(aud, 'sm8850_adsp_graph.h'))
    os.rename(os.path.join(aud, 'rec.h'), os.path.join(aud, 'sm8850_adsp_graph_rec.h'))
    with open(os.path.join(aud, 'sm8850_adsp_voice.h'), 'w') as f:
        f.write('/* (12-09 ims11) the call graphs, generated by build-ims11-kernel.sh (acdbopen.py) -- do not edit */\n')
        for name in ('vrx', 'vtx'):
            f.write(open(os.path.join(aud, name + '.h')).read())
            os.unlink(os.path.join(aud, name + '.h'))
    subprocess.run([sys.executable, '-I', os.path.join(tools, 'vcpmpack.py'), p.root, os.path.join(aud, 'voice-cal.bin')],
                   check=True, stdout=subprocess.DEVNULL)

    # --- UEFI: the phone's drivers with this port's patches, and its device tree
    binaries = os.environ.get('BINARIES')
    if not binaries or not os.path.isdir(os.path.join(binaries, 'infiniti')):
        die('BINARIES=Mu-Silicium\'s Binaries folder (with infiniti/: the OnePlus 15 drivers whose patches are ported)')
    dev = os.path.join(out, f'uefi/Binaries/{BOARD}')
    env = dict(os.environ, BINARIES=binaries, DEVICE=dev)
    subprocess.run([sys.executable, '-I', os.path.join(HERE, 'uefi-extract.py'), p.slot('uefi'), dev],
                   check=True, env=env)
    for cmd in (['uefi-port-patches.py', '--apply', 'SPMIDxe', 'ButtonsDxe', 'UsbConfigDxe', 'UsbMsdDxe'],
                ['uefi-patch-pmic.py'], ['uefi-patch-tz.py']):
        r = subprocess.run([sys.executable, '-I', os.path.join(HERE, cmd[0])] + cmd[1:], env=env, capture_output=True, text=True)
        if r.returncode:
            die(f'{cmd[0]} did not patch this phone\'s drivers:\n{r.stdout}{r.stderr}')
    copy(p.need('sys/firmware/fdt'), os.path.join(out, f'uefi/{BOARD}.dtb'))

    # --- the boot partition's verification block: at the offset its footer (the last 64 bytes, "AVBf") names
    # (the result keeps its name, boot_a-vbmeta.bin, for a phone whose HyperOS is in slot b too)
    boot_footer(p, out)
    print(f'arrange-phone-files: {out}: fw/ ({len(os.listdir(fw))} files), fw-system/, sensors.pack, '
          f'uefi/Binaries/{BOARD}, uefi/{BOARD}.dtb, boot_a-vbmeta.bin')


def boot_footer(p, out):
    path = p.slot('boot')
    name, boot = os.path.basename(path), open(path, 'rb').read()
    if boot[-64:-60] != b'AVBf':
        die(f'{name} has no AVB footer')
    offset = struct.unpack('>Q', boot[-64 + 20:-64 + 28])[0]
    if boot[offset:offset + 4] != b'AVB0':
        die(f'{name}: no vbmeta where its footer says')
    open(os.path.join(out, 'boot_a-vbmeta.bin'), 'wb').write(boot[offset:offset + 4096])


if __name__ == '__main__':
    main()
