"""Read the 368B:8D81 REV_0100 MI_02 configuration via its Windows USB hub.

Run with Python 3.8+. No elevation, device-function handles or packet capture.
Only advertised endpoints are reported, not traffic or firmware semantics.
"""

import ctypes as ct
import json
import struct
import sys
import uuid


def interfaces(data):
    """Parse one USB configuration, keeping MI_02 alternate settings separate."""
    if len(data) < 9 or data[:2] != b"\x09\x02" or int.from_bytes(data[2:4], "little") != len(data):
        raise ValueError("Invalid configuration length")
    result = []
    current = None
    offset = 9
    while offset < len(data):
        size = data[offset]
        if size < 2 or offset + size > len(data):
            raise ValueError("Invalid USB descriptor length")
        desc = data[offset:offset + size]
        offset += size
        if desc[1] == 4:
            if size < 9:
                raise ValueError("Short interface descriptor")
            current = None
            if desc[2] == 2:
                current = dict(alternate=desc[3], endpoint_count=desc[4],
                               class_subclass_protocol=desc[5:8].hex("/"), endpoints=[])
                result.append(current)
        elif desc[1] == 5 and current is not None:
            if size < 7:
                raise ValueError("Short endpoint descriptor")
            current["endpoints"].append(dict(
                address=f"0x{desc[2]:02x}", direction="IN" if desc[2] & 128 else "OUT",
                transfer=("control", "isochronous", "bulk", "interrupt")[desc[3] & 3],
                max_packet_bytes=int.from_bytes(desc[4:6], "little") & 0x7ff,
                interval=desc[6]))
    if not result or any(len(i["endpoints"]) != i["endpoint_count"] for i in result):
        raise ValueError("Missing MI_02 or inconsistent endpoint count")
    return result


def locate():
    """Resolve MI_02 -> composite device -> hub via Configuration Manager."""
    cm = ct.WinDLL("cfgmgr32")
    size = ct.c_uint32()

    def check(status):
        if status:
            raise RuntimeError(f"Configuration Manager error 0x{status:x}")

    flags = 0x101  # CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT
    check(cm.CM_Get_Device_ID_List_SizeW(ct.byref(size), "USB", flags))
    ids = ct.create_unicode_buffer(size.value)
    check(cm.CM_Get_Device_ID_ListW("USB", ids, size, flags))
    matches = [s for s in ids[:].split("\0")
               if s.upper().startswith("USB\\VID_368B&PID_8D81&MI_02\\")]
    if len(matches) != 1:
        raise RuntimeError(f"Expected one 368B:8D81 MI_02, found {len(matches)}")
    child, device, hub, port = (ct.c_uint32() for _ in range(4))
    check(cm.CM_Locate_DevNodeW(ct.byref(child), matches[0], 0))
    check(cm.CM_Get_Parent(ct.byref(device), child, 0))
    check(cm.CM_Get_Parent(ct.byref(hub), device, 0))
    size.value = 4
    check(cm.CM_Get_DevNode_Registry_PropertyW(
        device, 0x1d, None, ct.byref(port), ct.byref(size), 0))  # CM_DRP_ADDRESS
    if not 1 <= port.value <= 255:
        raise RuntimeError("Invalid USB port")
    hub_id = ct.create_unicode_buffer(200)  # MAX_DEVICE_ID_LEN
    check(cm.CM_Get_Device_IDW(hub, hub_id, len(hub_id), 0))
    guid = uuid.UUID("f18a0e88-c30c-11d0-8815-00a0c906bed8").bytes_le
    check(cm.CM_Get_Device_Interface_List_SizeW(ct.byref(size), guid, hub_id, 0))
    paths = ct.create_unicode_buffer(size.value)
    check(cm.CM_Get_Device_Interface_ListW(guid, hub_id, paths, size, 0))
    if not paths.value:
        raise RuntimeError("No USB hub interface found")
    return paths.value, port.value


def inspect():
    path, port = locate()
    kernel = ct.WinDLL("kernel32", use_last_error=True)
    kernel.CreateFileW.restype = ct.c_void_p
    # Zero desired access, shared read/write, OPEN_EXISTING. Only the hub is opened.
    handle = ct.c_void_p(kernel.CreateFileW(path, 0, 3, None, 3, 0, None))
    if handle.value == ct.c_void_p(-1).value:
        raise ct.WinError(ct.get_last_error())

    def query(code, request, size):
        buf = ct.create_string_buffer(request, size)
        count = ct.c_uint32()
        if not kernel.DeviceIoControl(handle, code, buf, size, buf, size, ct.byref(count), None):
            raise ct.WinError(ct.get_last_error())
        return buf.raw[:count.value]

    def connection():
        # USB_NODE_CONNECTION_INFORMATION_EX starts with port and device descriptor.
        info = query(0x220448, struct.pack("<I", port), 4096)
        if len(info) < 35 or info[4:6] != b"\x12\x01":
            raise ValueError("Invalid device descriptor")
        if struct.unpack_from("<HHH", info, 12) != (0x368b, 0x8d81, 0x0100):
            raise ValueError("Port does not contain 368B:8D81 REV_0100")
        if info[21:23] != b"\x01\x01":
            raise ValueError("Expected a single active configuration numbered 1")
        return info[:27]

    def configuration(length):
        # USB_DESCRIPTOR_REQUEST, GET_DESCRIPTOR(Configuration, index 0).
        req = struct.pack("<IBBHHH", port, 0x80, 6, 0x0200, 0, length)
        return query(0x220410, req, len(req) + length)[len(req):]

    try:
        before = connection()
        header = configuration(9)
        if len(header) != 9 or header[:2] != b"\x09\x02" or header[5] != before[22]:
            raise ValueError("Invalid configuration header")
        length = int.from_bytes(header[2:4], "little")
        if length < 9:
            raise ValueError("Invalid configuration length")
        data = configuration(length)
        if data[:9] != header or connection() != before:
            raise ValueError("USB device or configuration changed during inspection")
        return dict(device="368B:8D81", revision="0100", port=port, configuration=data[5],
                    interface_count=data[4], MI_02=interfaces(data))
    finally:
        kernel.CloseHandle(handle)


if __name__ == "__main__":
    if sys.platform != "win32":
        sys.exit("Requires Windows")
    try:
        print(json.dumps(inspect(), indent=2))
    except (OSError, RuntimeError, ValueError) as error:
        sys.exit(str(error))
