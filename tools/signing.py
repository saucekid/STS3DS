"""The key that signs updates and the workshop's list: the game takes nothing that isn't signed with it.
   python tools/signing.py --new      makes release-key.pem in the repo's folder (git-ignored), once, and src/net/release_key.h
   python tools/signing.py --public   src/net/release_key.h again, from the key
Keep a copy of release-key.pem somewhere safe and show it to nobody: whoever has it can put a program on every console that
updates, and without it no installed game takes another update."""
import os, re, shutil, subprocess, sys
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."); KEY = os.path.normpath(os.path.join(ROOT, "release-key.pem"))

def openssl(*a, data=None): return subprocess.run([shutil.which("openssl") or "C:/Program Files/Git/usr/bin/openssl.exe", *a], input=data, check=True, capture_output=True).stdout
def sign(text, key=KEY):
    """the text with its signature as the last line"""
    if not os.path.exists(key): sys.exit("There is no key at %s (see tools/signing.py)" % key)
    if public(key) != ours(): sys.exit("That key is not the one the game knows (src/net/release_key.h)")
    return text + b"sign " + openssl("dgst", "-sha256", "-sign", key, data=text).hex().encode() + b"\n"
def public(key):
    n = bytes.fromhex(openssl("rsa", "-in", key, "-noout", "-modulus").decode().strip().split("=")[1])
    if len(n) != 256: sys.exit("the key must have 2048 bits")
    return n
def ours(): return bytes(int(x, 16) for x in re.findall(r"0x(\w\w)\b", open(os.path.join(ROOT, "src", "net", "release_key.h")).read()))
def header():
    n = public(KEY); rows = "\n".join("    " + " ".join("0x%02x," % b for b in n[k:k + 16]) for k in range(0, 256, 16))
    with open(os.path.join(ROOT, "src", "net", "release_key.h"), "w", newline="\n") as f:
        f.write("#pragma once\n// The public half of the key that signs updates and the workshop's list (tools/signing.py writes this file).\n#include <cstdint>\nnamespace net {\nconstexpr uint8_t OURS[256] = {\n%s\n};\n}\n" % rows)

if __name__ == "__main__":
    if sys.argv[1:] == ["--new"]:
        if os.path.exists(KEY): sys.exit("%s is there already; it is never replaced" % KEY)
        openssl("genpkey", "-algorithm", "RSA", "-pkeyopt", "rsa_keygen_bits:2048", "-out", KEY); header(); print("made %s: keep a copy somewhere safe" % KEY)
    elif sys.argv[1:] == ["--public"]: header()
    else: sys.exit(__doc__)
