#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
root=$PWD
source build/profile.sh
revision=8f20c6f8d47d1057c9793aa23bd0a678d54084e3
source_dir=${MTP_SOURCE_DIR:-"$tools/umtprd"}
musl=$MUSL_ARM_PREFIX
headers=$WPA_LINUX_HEADERS
cc=$ARM_GCC
if [ ! -d "$source_dir" ]; then
  git clone https://github.com/viveris/uMTP-Responder.git "$source_dir"
fi
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
git -C "$source_dir" archive "$revision" | tar -x -C "$work"
cd "$work"
# Trace transfer operations without dumping filenames or file data to pstore.
python3 - <<'PY'
from pathlib import Path

path = Path("src/mtp.c")
source = path.read_text()
marker = "\tswitch( mtp_packet_hdr->code )"
assert source.count(marker) == 1
source = source.replace(marker, """\
\tunsigned int op = mtp_packet_hdr->code, type = mtp_packet_hdr->operation;
\tunsigned int tx = mtp_packet_hdr->tx_id;
\tint trace = op == MTP_OPERATION_OPEN_SESSION ||
\t            op == MTP_OPERATION_CLOSE_SESSION ||
\t            op == MTP_OPERATION_GET_STORAGE_IDS ||
\t            op == MTP_OPERATION_GET_STORAGE_INFO ||
\t            op == MTP_OPERATION_GET_OBJECT_HANDLES ||
\t            op == MTP_OPERATION_GET_OBJECT_PROP_LIST ||
\t            op == MTP_OPERATION_SEND_OBJECT_INFO ||
\t            op == MTP_OPERATION_SEND_OBJECT ||
\t            op == MTP_OPERATION_SEND_PARTIAL_OBJECT;
\tif (trace)
\t\tPRINT_ERROR("mtp begin op=0x%04X type=%u tx=%u bytes=%d", op, type, tx, rawsize);

""" + marker)
marker = "\t// Send the status response"
assert source.count(marker) == 1
source = source.replace(marker, """\
\tif (trace || (response_code != MTP_RESPONSE_OK && response_code != MTP_RESPONSE_NO_RESPONSE))
\t\tPRINT_ERROR("mtp handled op=0x%04X type=%u tx=%u response=0x%04X",
\t\t            op, type, tx, response_code);

""" + marker)
marker = "\t\t\twrite_usb(ctx->usb_ctx,EP_DESCRIPTOR_IN,ctx->wrbuffer,size);"
assert source.count(marker) == 1
source = source.replace(marker, """\
\t\t\tint sent = write_usb(ctx->usb_ctx, EP_DESCRIPTOR_IN, ctx->wrbuffer, size);
\t\t\tif (trace || sent != size)
\t\t\t\tPRINT_ERROR("mtp status op=0x%04X tx=%u sent=%d expected=%d", op, tx, sent, size);""")
path.write_text(source)

path = Path("src/usb_gadget.c")
source = path.read_text()
marker = "\t\t\tret = write (ctx->ep_handles[channel], buffer, size);"
assert source.count("\n" + marker + "\n") == 1
# A synchronous FunctionFS write can wait inside the kernel. SIGALRM ends
# only the responder process; init recreates the USB connection if it exits.
source = source.replace("\n" + marker + "\n", """
\t\t\tif (channel == EP_DESCRIPTOR_IN) alarm(8);
""" + marker + """
\t\t\tif (channel == EP_DESCRIPTOR_IN) {
\t\t\t\tint error = errno;
\t\t\t\talarm(0);
\t\t\t\terrno = error;
\t\t\t}
""")
for call, message in [
    ("ret = read (ctx->ep_handles[EP_DESCRIPTOR_OUT], buffer, maxsize);",
     'if (ret < 0) PRINT_ERROR("mtp USB read failed errno=%d limit=%d", errno, maxsize);'),
    ("ret = write (ctx->ep_handles[channel], buffer, size);",
     'if (ret != size) PRINT_ERROR("mtp USB write channel=%d sent=%d expected=%d errno=%d",'
     ' channel, ret, size, ret < 0 ? errno : 0);'),
]:
    assert source.count(call) == (1 if "read (" in call else 2)
    source = source.replace(call, call + "\n\t\t\t" + message)
path.write_text(source)

for name, length in (("mtp_op_getstorageids", "ofs"), ("mtp_op_getstorageinfo", "ofs"),
                     ("mtp_op_getobjectproplist", "sz")):
    path = Path(f"src/mtp_operations/{name}.c")
    source = path.read_text(encoding="latin-1")
    source = source.replace('#include "logs_out.h"', '#include <stdio.h>\n#include "logs_out.h"')
    marker = f"write_usb(ctx->usb_ctx,EP_DESCRIPTOR_IN,ctx->wrbuffer,{length});"
    assert source.count(marker) == 1, name
    source = source.replace(marker, f"""\
PRINT_ERROR("mtp data begin tx=%u bytes=%d", mtp_packet_hdr->tx_id, {length});
\tint sent = {marker}
\tPRINT_ERROR("mtp data end tx=%u sent=%d expected=%d", mtp_packet_hdr->tx_id, sent, {length});""")
    path.write_text(source, encoding="latin-1")
PY
mkdir -p "$root/artifacts/work"
"$cc" -std=gnu11 -Os -march=armv7-a -mfloat-abi=soft -fno-pie \
  -DCONFIG_USB_NON_BLOCKING_WRITE -D_FILE_OFFSET_BITS=64 -I inc \
  -isystem "$musl/include" -idirafter "$headers" -static -nostdlib \
  "$musl/lib/crt1.o" "$musl/lib/crti.o" src/*.c src/mtp_operations/*.c \
  -Wl,--start-group "$musl/lib/libc.a" -lgcc -Wl,--end-group "$musl/lib/crtn.o" \
  -o "$root/artifacts/work/umtprd"
cp LICENSE "$root/artifacts/work/umtprd.LICENSE"
