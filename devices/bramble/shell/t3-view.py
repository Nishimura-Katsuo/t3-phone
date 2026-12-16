"""Give the app a private loopback with exactly one forwarded TCP port."""
import asyncio
import os
import pwd
import socket
import subprocess

# The display seat is pinned to CPU 7. Let WebKit use the other cores too.
os.sched_setaffinity(0, range(os.cpu_count()))
os.nice(4)

# Start audio on demand in its own units. Never hold up SSH, networking,
# the phone shell or the T3 server on audio initialization.
try:
    if os.path.isfile('/etc/systemd/system/pixel-pulse.service'):
        subprocess.run(['/usr/bin/systemctl', '--no-block', 'start', 'pixel-pulse.service'],
                       timeout=3, check=True)
except (OSError, subprocess.SubprocessError):
    print('Pixel microphone service unavailable', flush=True)

address = ('127.0.0.1', 3773)
user = pwd.getpwnam('t3view')
def drop():
    os.setgroups([])
    os.setgid(user.pw_gid)
    os.setuid(user.pw_uid)
    os.chdir(user.pw_dir)

async def copy(reader, writer):
    try:
        while data := await reader.read(65536):
            writer.write(data)
            await writer.drain()
        writer.write_eof()
    except OSError:
        writer.close()

async def forward(reader, writer):
    try:
        remote, stream = await asyncio.open_connection(*address)
        try:
            await asyncio.gather(copy(reader, stream), copy(remote, writer))
        finally:
            stream.close()
    except OSError:
        pass
    finally:
        writer.close()

async def serve():
    server = await asyncio.start_server(forward, sock=listener)
    async with server:
        while not os.waitpid(child, os.WNOHANG)[0]:
            await asyncio.sleep(0.5)

# Only this helper runs as phone. No caller-supplied command, URL or arguments.
def pairing_service(channel):
    import json
    import time
    owner = pwd.getpwnam('phone')
    os.setgroups([])
    os.setgid(owner.pw_gid)
    os.setuid(owner.pw_uid)
    os.chdir(owner.pw_dir)
    env = dict(HOME=owner.pw_dir, USER=owner.pw_name, PATH='/usr/local/bin:/usr/bin:/bin',
               XDG_RUNTIME_DIR='/run/user/' + str(owner.pw_uid))
    last = -100
    while channel.recv(1):
        token = b'-'
        if time.monotonic() - last > 15 and not os.path.exists('.t3/disable-phone-pairing'):
            last = time.monotonic()
            try:
                result = subprocess.run(
                    ['.local/bin/t3', 'auth', 'pairing', 'create', '--label', 'Pixel shell',
                     '--ttl', '1m', '--json'], env=env, stdout=subprocess.PIPE,
                    stderr=subprocess.DEVNULL, check=True, timeout=10)
                token = json.loads(result.stdout)['credential'].encode('ascii')
            except (OSError, ValueError, KeyError, subprocess.SubprocessError):
                print('Local phone pairing unavailable', flush=True)
        channel.send(token)
    os._exit(0)

client, broker = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET)
if os.fork() == 0:
    client.close()
    os.close(3)
    os.close(4)
    pairing_service(broker)
broker.close()

host = os.open('/proc/self/ns/net', os.O_RDONLY)
os.unshare(os.CLONE_NEWNET)
subprocess.run(['/usr/bin/ip', 'link', 'set', 'lo', 'up'], check=True)
listener = socket.create_server(address)
child = os.fork()
if child == 0:
    os.close(host)
    listener.close()
    os.dup2(client.fileno(), 5)
    os.set_inheritable(5, True)
    drop()
    binary = '/usr/local/libexec/t3-webkit'
    os.execve(binary, [binary, 'app'], dict(HOME=user.pw_dir, USER=user.pw_name,
        PATH='/usr/bin:/bin', PULSE_SERVER='unix:/var/lib/t3view/run/mic.sock',
        PULSE_SOURCE='PixelMic', XDG_RUNTIME_DIR=user.pw_dir + '/run', GIO_USE_VFS='local',
        WEBKIT_DISABLE_COMPOSITING_MODE='1', WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS='1'))
os.close(3)
os.close(4)
client.close()
os.setns(host, os.CLONE_NEWNET)
os.close(host)
drop()
asyncio.run(serve())
