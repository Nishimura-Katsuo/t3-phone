"""OpenSSH ProxyCommand for T3's optional FunctionFS bulk endpoints on Windows."""
import ctypes as c
from ctypes import wintypes as w
import os
import queue
import secrets
import struct
import sys
import threading
import time
import uuid

GUID = "7ba28c50-9472-44c5-84e3-48338b292489"
MAX_DATA, OPEN, CLOSED = 16380, 0xfffe, 0xffff
FRAME = MAX_DATA + 4


def checked(result, func, args):
    if not result:
        raise c.WinError(c.get_last_error())
    return result


def api(lib, name, args, result=w.BOOL):
    fun = getattr(lib, name)
    fun.argtypes = args
    fun.restype = result
    if result is w.BOOL:
        fun.errcheck = checked
    return fun


def interfaces():
    cfg = c.WinDLL("cfgmgr32", use_last_error=True)
    match = c.create_string_buffer(uuid.UUID(GUID).bytes_le)
    length = w.ULONG()
    size = api(cfg, "CM_Get_Device_Interface_List_SizeW",
               [c.POINTER(w.ULONG), w.LPVOID, w.LPCWSTR, w.ULONG], w.ULONG)
    get = api(cfg, "CM_Get_Device_Interface_ListW",
              [w.LPVOID, w.LPCWSTR, w.LPWSTR, w.ULONG, w.ULONG], w.ULONG)
    if size(c.byref(length), match, None, 0):
        raise OSError("Interface lookup failed")
    buf = c.create_unicode_buffer(length.value)
    if get(match, None, buf, length, 0):
        raise OSError("Interface list changed")
    return [x for x in buf[:].split("\0") if "vid_1d6b&pid_0104&mi_01" in x.lower()]


class Pipe(c.Structure):
    _fields_ = [("type", c.c_int), ("id", w.BYTE), ("packet", w.USHORT), ("interval", w.BYTE)]


class Bulk:
    def __init__(self):
        paths = interfaces()
        if len(paths) != 1:
            raise OSError("Expected one T3 WinUSB interface")
        k = c.WinDLL("kernel32", use_last_error=True)
        usb = c.WinDLL("winusb", use_last_error=True)
        create = api(k, "CreateFileW", [w.LPCWSTR, w.DWORD, w.DWORD, w.LPVOID,
                      w.DWORD, w.DWORD, w.HANDLE], w.HANDLE)
        self.close_handle = api(k, "CloseHandle", [w.HANDLE])
        self.free = api(usb, "WinUsb_Free", [w.HANDLE])
        init = api(usb, "WinUsb_Initialize", [w.HANDLE, c.POINTER(w.HANDLE)])
        getpipe = api(usb, "WinUsb_QueryPipe", [w.HANDLE, w.BYTE, w.BYTE, c.POINTER(Pipe)])
        policy = api(usb, "WinUsb_SetPipePolicy", [w.HANDLE, w.BYTE, w.ULONG, w.ULONG, w.LPVOID])
        args = [w.HANDLE, w.BYTE, w.LPVOID, w.ULONG, c.POINTER(w.ULONG), w.LPVOID]
        self.read = api(usb, "WinUsb_ReadPipe", args)
        self.write = api(usb, "WinUsb_WritePipe", args)
        self.file = create(paths[0], 0xc0000000, 0, None, 3, 0x40000000, None)
        if self.file == w.HANDLE(-1).value:
            raise c.WinError(c.get_last_error())
        self.dev = w.HANDLE()
        init(self.file, c.byref(self.dev))
        pipes = {}
        for i in range(2):
            info = Pipe()
            getpipe(self.dev, 0, i, c.byref(info))
            if info.type != 2:
                raise OSError("Expected bulk pipe")
            pipes[bool(info.id & 0x80)] = info.id
            timeout = w.ULONG(4000)
            policy(self.dev, info.id, 3, c.sizeof(timeout), c.byref(timeout))
        self.tx, self.rx = pipes[False], pipes[True]
        self.buf = c.create_string_buffer(FRAME)
        self.seq = secrets.randbelow(65536)
        # OpenSSH can terminate its proxy after reading the final byte, while
        # FunctionFS still waits to complete one reply. Drain that one packet
        # before sending OPEN so a previous client cannot block a new one.
        short = w.ULONG(35)
        policy(self.dev, self.rx, 3, c.sizeof(short), c.byref(short))
        try:
            used = w.ULONG()
            self.read(self.dev, self.rx, self.buf, FRAME, c.byref(used), None)
        except OSError as e:
            if e.winerror != 121:
                raise
        finally:
            policy(self.dev, self.rx, 3, c.sizeof(timeout), c.byref(timeout))

    def close(self):
        self.free(self.dev)
        self.close_handle(self.file)

    def exchange(self, code, data=b""):
        self.seq = (self.seq + 1) & 0xffff
        request = struct.pack("<HH", self.seq, code) + data
        if len(request) % 64 == 0 and len(request) < FRAME:
            request += b"\0"
        used = w.ULONG()
        self.write(self.dev, self.tx, request, len(request), c.byref(used), None)
        if used.value != len(request):
            raise OSError("Short request")
        for _ in range(3):
            self.read(self.dev, self.rx, self.buf, FRAME, c.byref(used), None)
            if used.value < 4:
                raise OSError("Short reply")
            seq, n = struct.unpack_from("<HH", self.buf)
            if seq != self.seq:
                continue
            if n in (OPEN, CLOSED):
                return n, b""
            if n + 4 > used.value:
                raise OSError("Bad reply length")
            return n, self.buf[4:4+n]
        raise OSError("No matching USB reply")


def proxy(usb):
    if usb.exchange(OPEN)[0] != OPEN:
        raise ConnectionError("No SSH listener on bramble")
    packets = queue.Queue(64)

    def stdin_worker():
        while True:
            data = os.read(0, MAX_DATA)
            packets.put(data)
            if not data:
                return

    threading.Thread(target=stdin_worker, daemon=True).start()
    while True:
        try:
            data = packets.get_nowait()
            if not data:
                usb.exchange(CLOSED)
                return
        except queue.Empty:
            data = b""
        length, reply = usb.exchange(len(data), data)
        if length == CLOSED:
            return
        if length == OPEN:
            raise OSError("Unexpected OPEN")
        while reply:
            reply = reply[os.write(1, reply):]
        if not data and not length:
            time.sleep(0.001)


if __name__ == "__main__":
    import msvcrt
    for fd in (0, 1):
        msvcrt.setmode(fd, os.O_BINARY)
    device = Bulk()
    try:
        proxy(device)
    finally:
        device.close()
