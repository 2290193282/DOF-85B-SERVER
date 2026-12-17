"""Exercise the native OpenSSL build with real RSA and loopback TLS."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import socket
import ssl
import subprocess
import time

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--openssl',type=Path,required=True)
    parser.add_argument('--output',type=Path,required=True)
    args=parser.parse_args();binary=args.openssl.resolve();root=args.output.resolve();root.mkdir(parents=True,exist_ok=True)
    env=dict(os.environ,OPENSSL_CONF=os.devnull)
    def run(*arguments,ok=True):
        result=subprocess.run([str(binary),*arguments],cwd=root,env=env,capture_output=True,text=True,timeout=30)
        if ok and result.returncode:raise RuntimeError(result.stderr)
        return result
    version=run('version').stdout.strip();data=b'DNF native Windows dependency test\x00\xff'*2048;(root/'input.bin').write_bytes(data)
    digest=run('dgst','-sha256','input.bin').stdout.strip();assert digest.endswith(hashlib.sha256(data).hexdigest())
    run('genpkey','-algorithm','RSA','-pkeyopt','rsa_keygen_bits:2048','-out','private.pem')
    run('pkey','-in','private.pem','-pubout','-out','public.pem')
    run('dgst','-sha256','-sign','private.pem','-out','signature.bin','input.bin')
    assert 'Verified OK' in run('dgst','-sha256','-verify','public.pem','-signature','signature.bin','input.bin').stdout
    (root/'modified.bin').write_bytes(data+b'changed')
    assert run('dgst','-sha256','-verify','public.pem','-signature','signature.bin','modified.bin',ok=False).returncode!=0
    run('req','-new','-x509','-key','private.pem','-sha256','-days','1','-subj','/CN=localhost','-addext','subjectAltName=DNS:localhost,IP:127.0.0.1','-out','certificate.pem')
    with socket.socket() as reservation:reservation.bind(('127.0.0.1',0));port=reservation.getsockname()[1]
    with (root/'tls-server.log').open('wb') as log:
        server=subprocess.Popen([str(binary),'s_server','-accept',f'127.0.0.1:{port}','-cert','certificate.pem','-key','private.pem','-www','-quiet'],cwd=root,env=env,stdin=subprocess.DEVNULL,stdout=log,stderr=log,creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))
        try:
            context=ssl.create_default_context(cafile=str(root/'certificate.pem'))
            deadline=time.monotonic()+10
            while True:
                try:connection=socket.create_connection(('127.0.0.1',port),timeout=2);break
                except OSError:
                    if time.monotonic()>deadline:raise
                    time.sleep(.05)
            with context.wrap_socket(connection,server_hostname='localhost') as secure:
                protocol=secure.version();secure.sendall(b'GET / HTTP/1.0\r\nHost: localhost\r\n\r\n');response=b''
                while True:
                    chunk=secure.recv(65536)
                    if not chunk:break
                    response+=chunk
                assert response.startswith(b'HTTP/1.0 200') and b's_server' in response
            try:
                with socket.create_connection(('127.0.0.1',port),timeout=2) as raw:
                    with context.wrap_socket(raw,server_hostname='wrong-host.invalid'):pass
            except ssl.SSLCertVerificationError:pass
            else:raise AssertionError('wrong TLS hostname accepted')
            try:
                with socket.create_connection(('127.0.0.1',port),timeout=2) as raw:
                    with ssl.create_default_context().wrap_socket(raw,server_hostname='localhost'):pass
            except ssl.SSLCertVerificationError:pass
            else:raise AssertionError('untrusted TLS certificate accepted')
        finally:
            server.terminate()
            try:server.wait(timeout=5)
            except subprocess.TimeoutExpired:server.kill();server.wait()
    receipt={'version':version,'binary_sha256':hashlib.sha256(binary.read_bytes()).hexdigest(),'sha256':True,'rsa_sign_verify':True,'rsa_tamper_rejected':True,'loopback_tls':protocol,'hostname_rejected':True,'untrusted_certificate_rejected':True,'server_response_bytes':len(response)}
    (root/'result.json').write_text(json.dumps(receipt,indent=2)+'\n',encoding='utf-8');print(json.dumps(receipt))
if __name__=='__main__':main()
