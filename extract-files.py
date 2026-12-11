#!/usr/bin/env -S PYTHONPATH=../../../tools/extract-utils python3
#
# SPDX-FileCopyrightText: The LineageOS Project
# SPDX-License-Identifier: Apache-2.0
#

import struct
import zlib
from pathlib import Path

import extract_utils.tools
from extract_utils.fixups_blob import (
    blob_fixup,
    blob_fixups_user_type,
)
from extract_utils.fixups_lib import (
    lib_fixups,
    lib_fixups_user_type,
)
from extract_utils.main import (
    ExtractUtils,
    ExtractUtilsModule,
)

namespace_imports = [
    'device/xiaomi/sm8850-common',
    'hardware/qcom-caf/sm8850',
    'hardware/xiaomi',
    'vendor/qcom/opensource/commonsys-intf/display',
    'vendor/xiaomi/sm8850-common',
]

lib_fixups: lib_fixups_user_type = {
    **lib_fixups,
}

thales_libraries = (
    'lib_android_keymaster_keymint_utils_V3',
    'libcppbor',
    'libcppbor_external',
    'libcppcose_rkp',
    'libkeymaster_messages',
    'libkeymaster_portable',
    'libsoft_attestation_cert',
)

thales_keymint_fixup = blob_fixup()
for library in thales_libraries:
    thales_keymint_fixup.replace_needed(f'{library}.so', f'{library}_prebuilt.so')

_QTI_CRC64_POLY = 0x42F0E1EBA9EA3693


def _qti_crc64(data: bytes) -> int:
    table = []
    for i in range(256):
        c = i
        for _ in range(8):
            c = ((c >> 1) ^ _QTI_CRC64_POLY) if c & 1 else c >> 1
        table.append(c)

    c = 0xFFFFFFFFFFFFFFFF
    for b in data:
        c = table[(c ^ b) & 0xFF] ^ (c >> 8)
    for b in struct.pack('<I', len(data)):
        c = table[(c ^ b) & 0xFF] ^ (c >> 8)
    return c ^ 0xFFFFFFFFFFFFFFFF


def _parse_sensormodule_sections(raw: bytes):
    count = struct.unpack_from('<I', raw, 0xA4)[0]
    assert count == 4, f'unexpected section count {count}'

    entries = [
        struct.unpack_from('<III', raw, 0xA8 + i * 12) for i in range(count)
    ]
    assert [entry[0] for entry in entries] == [0, 3, 2, 1], (
        f'unexpected section order {entries}'
    )
    assert entries[0][1] == 0xD8
    sections = {kind: raw[offset:offset + size] for kind, offset, size in entries}
    return raw[:0xD8], sections


def blob_fixup_ovx9500_4k120(_ctx, _file, file_path: str, *_args, **_kwargs) -> None:
    target = Path(file_path)
    target_raw = target.read_bytes()

    expected_crc = struct.unpack_from('<Q', target_raw, len(target_raw) - 8)[0]
    actual_crc = _qti_crc64(target_raw[:-8])
    assert expected_crc == actual_crc, (
        f'CRC mismatch on {file_path}: '
        f'exp=0x{expected_crc:016x} got=0x{actual_crc:016x}'
    )

    header_raw, sections = _parse_sensormodule_sections(target_raw)
    t0, t3, t2, t1 = sections[0], sections[3], sections[2], sections[1]
    assert len(t3) % 12 == 0

    candidates = []
    for i in range(0, len(t3), 12):
        offset, size, symbol = struct.unpack_from('<III', t3, i)
        if 0x1000 < size < 0x10000 and size % 0x1D8 == 0:
            candidates.append((i, offset, size, symbol))
    assert len(candidates) == 1, f'ambiguous resolutionData: {candidates}'
    m3_idx, res_off, res_size, res_sym = candidates[0]
    old_count = res_size // 0x1D8

    for idx in range(old_count):
        mode_off = res_off + idx * 0x1D8
        fll = struct.unpack_from('<I', t1, mode_off + 0x38)[0]
        fps = struct.unpack_from('<d', t1, mode_off + 0x50)[0]
        if fll == 833 and fps == 120.0:
            return

    donor_path = Path(__file__).parent / 'camera/ovx9500_4k120_donor.zlib'
    donor_raw = zlib.decompress(donor_path.read_bytes())

    donor_header_size = struct.calcsize('<4sIIIIII')
    (
        magic,
        base_sym,
        donor_pay_base_off,
        res30_len,
        pay_len,
        app3_len,
        new_sym_count,
    ) = struct.unpack_from('<4sIIIIII', donor_raw, 0)
    assert magic == b'OV4K', f'bad donor magic {magic!r}'

    pos = donor_header_size
    res30 = bytearray(donor_raw[pos:pos + res30_len])
    pos += res30_len
    pay = bytearray(donor_raw[pos:pos + pay_len])
    pos += pay_len
    app3 = bytearray(donor_raw[pos:pos + app3_len])
    pos += app3_len
    sym_table = donor_raw[pos:]
    assert len(sym_table) == new_sym_count * 5

    # pudding 的两种主摄驱动仅对索引 27 及以下执行 DCG 位图判断。
    assert 28 <= old_count < 32, f'unsupported OVX9500 mode count {old_count}'

    t1_mut = bytearray(t1)
    needle = struct.pack('<III', res_sym - 1, old_count, res_sym)
    search_start = max(0, res_off - 32)
    rel = t1_mut.find(needle, search_start, res_off + 4)
    assert rel != -1, (
        f'could not locate mode count {old_count} before res_off=0x{res_off:x}'
    )
    struct.pack_into('<I', t1_mut, rel + 4, old_count + 1)

    target_base_sym = len(t3) // 12
    sym_delta = target_base_sym - base_sym

    assert struct.unpack_from('<I', res30, 0x84)[0] == 35
    struct.pack_into('<I', res30, 0x84, 20)

    for i in range(new_sym_count):
        kind, offset = struct.unpack_from('<BI', sym_table, i * 5)
        new_sym = base_sym + i + sym_delta
        if kind == 0:
            struct.pack_into('<I', res30, offset, new_sym)
        else:
            struct.pack_into('<I', pay, offset, new_sym)

    new_res_off = len(t1_mut)
    new_res_size = res_size + 0x1D8
    new_pay_off = new_res_off + new_res_size
    pay_off_delta = new_pay_off - donor_pay_base_off
    new_t1 = (
        bytes(t1_mut)
        + t1[res_off:res_off + res_size]
        + bytes(res30)
        + bytes(pay)
    )

    t3_mut = bytearray(t3)
    struct.pack_into('<III', t3_mut, m3_idx, new_res_off, new_res_size, res_sym)
    for i in range(0, len(app3), 12):
        offset, size, symbol = struct.unpack_from('<III', app3, i)
        if size == 0 and symbol == 0:
            continue
        struct.pack_into(
            '<III', app3, i, offset + pay_off_delta, size, symbol + sym_delta
        )
    new_t3 = bytes(t3_mut) + bytes(app3)

    off0 = 0xD8
    off3 = off0 + len(t0)
    off2 = off3 + len(new_t3)
    off1 = off2 + len(t2)
    header_mut = bytearray(header_raw)
    struct.pack_into('<III', header_mut, 0xA8, 0, off0, len(t0))
    struct.pack_into('<III', header_mut, 0xA8 + 12, 3, off3, len(new_t3))
    struct.pack_into('<III', header_mut, 0xA8 + 24, 2, off2, len(t2))
    struct.pack_into('<III', header_mut, 0xA8 + 36, 1, off1, len(new_t1))

    body = bytearray(bytes(header_mut) + t0 + new_t3 + t2 + new_t1)
    struct.pack_into('<I', body, 0x1C, len(body))
    body_final = bytes(body)
    patched = body_final + struct.pack('<Q', _qti_crc64(body_final))
    assert _qti_crc64(patched[:-8]) == struct.unpack_from(
        '<Q', patched, len(patched) - 8
    )[0]

    _, out_sections = _parse_sensormodule_sections(patched)
    new_mode_off = new_res_off + old_count * 0x1D8
    new_mode_fll = struct.unpack_from('<I', out_sections[1], new_mode_off + 0x38)[0]
    new_mode_fps = struct.unpack_from('<d', out_sections[1], new_mode_off + 0x50)[0]
    new_mode_settle = struct.unpack_from('<I', out_sections[1], new_mode_off + 0x84)[0]
    new_mode_sym = struct.unpack_from('<I', out_sections[1], new_mode_off + 0x9C)[0]
    _, reg_size, _ = struct.unpack_from('<III', out_sections[3], new_mode_sym * 12)
    assert new_mode_fll == 833 and new_mode_fps == 120.0 and new_mode_settle == 20
    assert reg_size == 47040

    target.write_bytes(patched)


blob_fixups: blob_fixups_user_type = {
    'odm/etc/camera/camxoverridesettings.txt': blob_fixup()
        .regex_replace(
            r'VideoSizeCustom=0@3001@30\|0@8@60(?!\|0@8@120)',
            'VideoSizeCustom=0@3001@30|0@8@60|0@8@120',
        ),
    (
        'odm/lib64/camera/com.qti.sensormodule.pudding_ofilm_ovx9500_wide_ii.bin',
        'odm/lib64/camera/com.qti.sensormodule.pudding_sunny_ovx9500_wide_i.bin',
    ): blob_fixup().call(blob_fixup_ovx9500_4k120),
    'vendor/etc/sensors/hals.conf': blob_fixup()
        .regex_replace(r'(?m)^sensors\.qsh\.so$', 'sensors.qsh_wrapper.so'),
    'vendor/bin/init.kernel.post_boot-memory.sh': blob_fixup()
        .regex_replace(
            r'function configure_zram_parameters\(\) \{[\s\S]*?\n\}',
            '''function configure_zram_parameters() {
    if [ ! -e /sys/block/zram0/comp_algorithm ] || [ ! -e /sys/block/zram0/disksize ]; then
        log -t ZRAM -p e "zram0 未就绪，跳过交换空间初始化"
        return 1
    fi

    if echo zstdp > /sys/block/zram0/comp_algorithm; then
        zram_algorithm=zstdp
        log -t ZRAM -p i "使用 zstdp 压缩算法"
    elif echo zstd > /sys/block/zram0/comp_algorithm; then
        zram_algorithm=zstd
        log -t ZRAM -p i "zstdp 不可用，使用 zstd 压缩算法"
    else
        log -t ZRAM -p e "zstdp 和 zstd 均不可用，跳过交换空间初始化"
        return 1
    fi

    if [ -f /sys/block/zram0/use_dedup ]; then
        echo 1 > /sys/block/zram0/use_dedup
    fi

    if ! echo 17179869184 > /sys/block/zram0/disksize; then
        if [ "$zram_algorithm" != "zstdp" ]; then
            log -t ZRAM -p e "设置 zram0 为 16 GiB 失败"
            return 1
        fi

        log -t ZRAM -p w "zstdp 初始化失败，切换到 zstd 并重试一次"
        if ! echo zstd > /sys/block/zram0/comp_algorithm; then
            log -t ZRAM -p e "切换到 zstd 压缩算法失败"
            return 1
        fi
        zram_algorithm=zstd
        if ! echo 17179869184 > /sys/block/zram0/disksize; then
            log -t ZRAM -p e "使用 zstd 重试设置 zram0 为 16 GiB 仍然失败"
            return 1
        fi
    fi

    # SLAB_STORE_USER 会增加 zram 的句柄和页元数据开销。
    if [ -e /sys/kernel/slab/zs_handle ]; then
        echo 0 > /sys/kernel/slab/zs_handle/store_user
    fi
    if [ -e /sys/kernel/slab/zspage ]; then
        echo 0 > /sys/kernel/slab/zspage/store_user
    fi

    if ! mkswap /dev/block/zram0; then
        log -t ZRAM -p e "为 zram0 创建交换签名失败"
        return 1
    fi
    if ! swapon /dev/block/zram0 -p 32758; then
        log -t ZRAM -p e "启用 zram0 交换空间失败"
        return 1
    fi
}'''.replace('    ', '\t')
        ),
    (
        'odm/bin/hw/android.hardware.security.keymint-service.strongbox-thales',
        'odm/lib64/libjc_keymint-thales.so',
        *(f'vendor/lib64/{library}_prebuilt.so' for library in thales_libraries),
    ): thales_keymint_fixup,
'odm/bin/hw/vendor.xiaomi.sensor.citsensorservice.aidl': blob_fixup()
        .replace_needed('libtinyxml2.so', 'libtinyxml2-v36.so')
        .replace_needed('android.hardware.graphics.common-V6-ndk.so',
                        'android.hardware.graphics.common-V7-ndk.so'),
    (
        'odm/etc/camera/snsc_bokeh_motiontuning.xml',
        'odm/etc/camera/snsc_enhance_motiontuning.xml',
        'odm/etc/camera/snsc_noface_motiontuning.xml',
        'odm/etc/camera/snsc_motiontuning.xml'
    ): blob_fixup()
        .regex_replace('xml=version', 'xml version'),
    (
        'vendor/lib64/libcameraopt.so',
    ): blob_fixup()
        .add_needed('libprocessgroup_shim.so'),
    (
        'odm/lib64/libAncHumanPreviewBokeh.so',
        'odm/lib64/libarcsoft_beautyshot.so',
        'odm/lib64/libMiEmojiEffect.so',
        'odm/lib64/libMiPhotoFilter.so',
        'odm/lib64/libMiVideoFilter.so',
        'odm/lib64/libwa_widelens_undistort.so',
    ): blob_fixup()
        .clear_symbol_version('AHardwareBuffer_allocate')
        .clear_symbol_version('AHardwareBuffer_describe')
        .clear_symbol_version('AHardwareBuffer_lockPlanes')
        .clear_symbol_version('AHardwareBuffer_release')
        .clear_symbol_version('AHardwareBuffer_unlock')
        .clear_symbol_version('AHardwareBuffer_lock')
        .clear_symbol_version('AHardwareBuffer_isSupported'),
    (
       'odm/lib64/camera/components/com.qti.node.dewarp.so',
       'odm/lib64/vendor.qti.hardware.camera.offlinecamera-service-impl.so',
    ): blob_fixup()
        .replace_needed(
            'android.hardware.graphics.allocator-V1-ndk.so',
            'android.hardware.graphics.allocator-V2-ndk.so'
        ),
    (
       'vendor/lib64/vendor.xiaomi.hardware.camera.injection-V1-ndk.so',
       'vendor/lib64/vendor.xiaomi.hardware.camera.injection-client.so',
       'vendor/lib64/vendor.xiaomi.hardware.camera.injection-service.so',
    ): blob_fixup()
        .replace_needed(
            'android.hardware.camera.device-V1-ndk.so',
            'android.hardware.camera.device-V2-ndk.so'
        ),
    (
        'odm/lib64/camera/plugins/com.xiaomi.plugin.losslessjpeg.so'
    ): blob_fixup()
        .replace_needed(
            'libdng_sdk.so',
            'libdng_sdk-pudding.so'
        ),
    (
        "odm/bin/hw/vendor.qti.camera.provider-service_64",
        "odm/lib64/camera/components/com.mi.node.fd.so",
        "odm/lib64/camera/components/com.qti.node.fd.so",
        "odm/lib64/camera/dynamicplugins/com.xiaomi.plugin.mialgoallinone.so",
        "odm/lib64/camera/plugins/com.xiaomi.plugin.anchor.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.asd.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offcamb2y.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offcamformatconvertor.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offcamheic.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offcamjpeg.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offcammfnr.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offcammlawb.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offcamyuveis.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offcamyuvreprocess.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offcamyuvsplit.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offlineawbideal.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offlineb2y.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offlineehdr.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offlineformatconvertor.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offlinehdrraw2y.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offlineheic.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offlinei2y.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offlinejpeg.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offlinemfnr.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offlinemlawb.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offlinetintless.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offlinetintlesshdr.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offlineyuveis.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offlineyuvreprocess.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offlineyuvsplit.so",
        "odm/lib64/camera/preloadplugins/com.xiaomi.plugin.offlineyuvwarp.so",
        "odm/lib64/com.xiaomi.plugin.ecdengine.so",
        "odm/lib64/com.xiaomi.stubv1.camx.so",
        "odm/lib64/hw/camera.qcom.core.so",
        "odm/lib64/libcamxdumpinforecorder.so",
        "odm/lib64/libmicamera_hal_core.so",
        "odm/lib64/libsimulation.so",
    ): blob_fixup()
        .replace_needed(
            'libtinyxml2.so',
            'libtinyxml2-v36.so'
        ),
    'odm/bin/hw/vendor.xiaomi.sensor.citsensorservice.aidl': blob_fixup()
        .replace_needed('libtinyxml2.so', 'libtinyxml2-v36.so')
        .replace_needed('android.hardware.graphics.common-V6-ndk.so',
                        'android.hardware.graphics.common-V7-ndk.so'),
}  # fmt: skip


module = ExtractUtilsModule(
    'pudding',
    'xiaomi',
    blob_fixups=blob_fixups,
    lib_fixups=lib_fixups,
    namespace_imports=namespace_imports,
    add_firmware_proprietary_file=True,
)

if __name__ == '__main__':
    utils = ExtractUtils.device_with_common(
        module, 'sm8850-common', module.vendor
    )
    utils.run()
