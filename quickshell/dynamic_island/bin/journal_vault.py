#!/usr/bin/env python3
"""
RAM-only age-v1 (scrypt passphrase) journal vault helper for Dynamic Island.

Spec-compatible with https://age-encryption.org/v1:
  - scrypt recipient stanza (wrap key derived with salt "age-encryption.org/v1/scrypt" + 16-byte salt)
  - HKDF-SHA256 header MAC ("header") and STREAM payload key ("payload")
  - ChaCha20-Poly1305 64 KiB STREAM chunks

Protocol: reads a single JSON object from stdin, writes a single JSON object to stdout.
Passphrases never appear in argv, environment variables, or disk files.
Plaintext entries never touch disk; only immutable flat UUIDv4 .age files exist in ~/.vault/entries/.
"""

from __future__ import annotations

import base64
import datetime as dt
import hashlib
import hmac
import json
import os
import re
import socket
import sys
import uuid
from pathlib import Path
from typing import Any

from cryptography.exceptions import InvalidTag
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric.x25519 import X25519PrivateKey, X25519PublicKey
from cryptography.hazmat.primitives.ciphers.aead import ChaCha20Poly1305
from cryptography.hazmat.primitives.kdf.hkdf import HKDF
from cryptography.hazmat.primitives.kdf.scrypt import Scrypt

AGE_VERSION_LINE = b"age-encryption.org/v1\n"
AGE_SCRYPT_LABEL = b"age-encryption.org/v1/scrypt"
AGE_X25519_LABEL = b"age-encryption.org/v1/X25519"
AGE_HEADER_INFO = b"header"
AGE_PAYLOAD_INFO = b"payload"
AGE_CHUNK_SIZE = 65536
AGE_TAG_SIZE = 16
AGE_MAX_WORK_FACTOR = 22
DEFAULT_WORK_FACTOR = 14  # 16 MiB scrypt: fast on Android/Hermes while still supporting reading wf=18+ files
VAULT_MAGIC = "journal-vault-v1"
KEY_MAGIC = "journal-vault-key-v1"
TODO_KEY_MAGIC = "journal-todo-key-v1"
DEFAULT_VAULT_DIR = Path.home() / ".vault"
META_FILENAME = "vault.meta.age"
KEY_FILENAME = "vault.key.age"
TODO_KEY_FILENAME = "todo.key.age"
ENTRIES_DIRNAME = "entries"
TODO_DIRNAME = "todos"
STIGNORE_FILENAME = ".stignore"
UUID_RE = re.compile(r"^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}\.age$")


class VaultError(Exception):
    """Domain error returned cleanly as JSON."""


def _b64_nopad_encode(raw: bytes) -> bytes:
    return base64.b64encode(raw).rstrip(b"=")


def _b64_nopad_decode(data: bytes) -> bytes:
    if not data or any(b in (ord("="), ord("\n"), ord("\r"), ord(" ")) for b in data):
        raise VaultError("Invalid base64 encoding in age header.")
    pad = (-len(data)) % 4
    try:
        return base64.b64decode(data + b"=" * pad, validate=True)
    except Exception as exc:
        raise VaultError("Malformed base64 in age header.") from exc


def _hkdf_sha256(ikm: bytes, salt: bytes | None, info: bytes, length: int = 32) -> bytes:
    return HKDF(
        algorithm=hashes.SHA256(),
        length=length,
        salt=salt,
        info=info,
    ).derive(ikm)


def _scrypt_wrap_key(passphrase: str, raw_salt: bytes, work_factor: int) -> bytes:
    if not (1 <= work_factor <= AGE_MAX_WORK_FACTOR):
        raise VaultError(f"Unsupported age scrypt work factor: {work_factor}")
    kdf = Scrypt(
        salt=AGE_SCRYPT_LABEL + raw_salt,
        length=32,
        n=1 << work_factor,
        r=8,
        p=1,
    )
    return kdf.derive(passphrase.encode("utf-8"))


def _chunk_nonce(counter: int, is_final: bool) -> bytes:
    if counter < 0 or counter >= (1 << 88):
        raise VaultError("STREAM chunk counter overflow.")
    return counter.to_bytes(11, "big") + (b"\x01" if is_final else b"\x00")


def _encrypt_stream_payload(file_key: bytes, plaintext: bytes) -> bytes:
    payload_nonce = os.urandom(16)
    payload_key = _hkdf_sha256(file_key, salt=payload_nonce, info=AGE_PAYLOAD_INFO, length=32)
    aead = ChaCha20Poly1305(payload_key)

    chunks: list[bytes] = [payload_nonce]
    total = len(plaintext)
    if total == 0:
        chunks.append(aead.encrypt(_chunk_nonce(0, True), b"", b""))
    else:
        offset = 0
        counter = 0
        while offset < total:
            end = min(offset + AGE_CHUNK_SIZE, total)
            is_final = end >= total
            chunks.append(aead.encrypt(_chunk_nonce(counter, is_final), plaintext[offset:end], b""))
            offset = end
            counter += 1
    return b"".join(chunks)


def _decrypt_stream_payload(file_key: bytes, payload: bytes) -> bytes:
    if len(payload) < 16 + AGE_TAG_SIZE:
        raise VaultError("Truncated age STREAM payload.")
    payload_nonce = payload[:16]
    stream_data = payload[16:]

    payload_key = _hkdf_sha256(file_key, salt=payload_nonce, info=AGE_PAYLOAD_INFO, length=32)
    aead = ChaCha20Poly1305(payload_key)

    enc_chunk_size = AGE_CHUNK_SIZE + AGE_TAG_SIZE
    out: list[bytes] = []
    offset = 0
    counter = 0
    total = len(stream_data)

    while offset < total:
        remaining = total - offset
        is_final = remaining <= enc_chunk_size
        end = offset + (remaining if is_final else enc_chunk_size)
        chunk = stream_data[offset:end]
        if len(chunk) < AGE_TAG_SIZE:
            raise VaultError("Truncated age STREAM chunk.")
        try:
            plain = aead.decrypt(_chunk_nonce(counter, is_final), chunk, b"")
        except InvalidTag as exc:
            raise VaultError("Corrupted age STREAM payload.") from exc
        out.append(plain)
        offset = end
        counter += 1

    return b"".join(out)


def generate_x25519_keypair() -> tuple[bytes, bytes]:
    """Generate a raw 32-byte (private, public) X25519 keypair."""
    priv = X25519PrivateKey.generate()
    pub = priv.public_key()
    priv_raw = priv.private_bytes(
        encoding=serialization.Encoding.Raw,
        format=serialization.PrivateFormat.Raw,
        encryption_algorithm=serialization.NoEncryption(),
    )
    pub_raw = pub.public_bytes(
        encoding=serialization.Encoding.Raw,
        format=serialization.PublicFormat.Raw,
    )
    return priv_raw, pub_raw


def age_encrypt_x25519(plaintext: bytes, recipient_pub: bytes) -> bytes:
    """Encrypt bytes using the standard age-v1 X25519 recipient format (no scrypt)."""
    if len(recipient_pub) != 32:
        raise VaultError("Invalid X25519 recipient public key length.")
    file_key = os.urandom(16)
    ephem_priv = X25519PrivateKey.generate()
    ephem_pub = ephem_priv.public_key().public_bytes(
        encoding=serialization.Encoding.Raw,
        format=serialization.PublicFormat.Raw,
    )
    shared = ephem_priv.exchange(X25519PublicKey.from_public_bytes(recipient_pub))
    wrap_key = _hkdf_sha256(shared, salt=ephem_pub + recipient_pub, info=AGE_X25519_LABEL, length=32)
    wrapped_key = ChaCha20Poly1305(wrap_key).encrypt(b"\x00" * 12, file_key, b"")

    header_prefix = (
        AGE_VERSION_LINE
        + b"-> X25519 "
        + _b64_nopad_encode(ephem_pub)
        + b"\n"
        + _b64_nopad_encode(wrapped_key)
        + b"\n"
        + b"---"
    )
    mac_key = _hkdf_sha256(file_key, salt=None, info=AGE_HEADER_INFO, length=32)
    header_mac = hmac.new(mac_key, header_prefix, hashlib.sha256).digest()
    header = header_prefix + b" " + _b64_nopad_encode(header_mac) + b"\n"
    return header + _encrypt_stream_payload(file_key, plaintext)


def age_decrypt_x25519(ciphertext: bytes, identity_priv: bytes) -> bytes:
    """Decrypt bytes encoded in the standard age-v1 X25519 recipient format."""
    if len(identity_priv) != 32:
        raise VaultError("Invalid X25519 identity private key length.")
    if not ciphertext.startswith(AGE_VERSION_LINE):
        raise VaultError("Not an age-encryption.org/v1 file.")

    mac_marker = ciphertext.find(b"\n--- ")
    if mac_marker == -1:
        raise VaultError("Missing age header MAC terminator.")
    mac_line_end = ciphertext.find(b"\n", mac_marker + 1)
    if mac_line_end == -1:
        raise VaultError("Truncated age header MAC line.")

    header_for_mac = ciphertext[: mac_marker + 4]
    expected_mac = _b64_nopad_decode(ciphertext[mac_marker + 5 : mac_line_end])
    if len(expected_mac) != 32:
        raise VaultError("Invalid age header MAC length.")

    body_lines = ciphertext[len(AGE_VERSION_LINE) : mac_marker].split(b"\n")
    if len(body_lines) != 2:
        raise VaultError("Expected a single X25519 recipient stanza.")
    args = body_lines[0].split(b" ")
    if len(args) != 3 or args[0] != b"->" or args[1] != b"X25519":
        raise VaultError("Unsupported age recipient stanza.")

    ephem_pub = _b64_nopad_decode(args[2])
    if len(ephem_pub) != 32:
        raise VaultError("Invalid X25519 ephemeral share length.")
    wrapped_key = _b64_nopad_decode(body_lines[1])
    if len(wrapped_key) != 16 + AGE_TAG_SIZE:
        raise VaultError("Invalid wrapped file key length.")

    priv = X25519PrivateKey.from_private_bytes(identity_priv)
    recipient_pub = priv.public_key().public_bytes(
        encoding=serialization.Encoding.Raw,
        format=serialization.PublicFormat.Raw,
    )
    try:
        shared = priv.exchange(X25519PublicKey.from_public_bytes(ephem_pub))
    except ValueError as exc:
        raise VaultError("Invalid X25519 ephemeral share.") from exc
    if shared == b"\x00" * 32:
        raise VaultError("Invalid X25519 shared secret.")
    wrap_key = _hkdf_sha256(shared, salt=ephem_pub + recipient_pub, info=AGE_X25519_LABEL, length=32)
    try:
        file_key = ChaCha20Poly1305(wrap_key).decrypt(b"\x00" * 12, wrapped_key, b"")
    except InvalidTag as exc:
        raise VaultError("Wrong key or corrupted file.") from exc

    mac_key = _hkdf_sha256(file_key, salt=None, info=AGE_HEADER_INFO, length=32)
    actual_mac = hmac.new(mac_key, header_for_mac, hashlib.sha256).digest()
    if not hmac.compare_digest(actual_mac, expected_mac):
        raise VaultError("Age header MAC verification failed.")

    return _decrypt_stream_payload(file_key, ciphertext[mac_line_end + 1 :])


def age_decrypt_auto(ciphertext: bytes, passphrase: str, identity_priv: bytes | None = None) -> bytes:
    """Decrypt either an X25519 entry (fast, no scrypt) or a legacy scrypt entry."""
    if ciphertext.startswith(AGE_VERSION_LINE + b"-> X25519 "):
        if identity_priv is None:
            raise VaultError("Vault X25519 key is required to decrypt this entry.")
        return age_decrypt_x25519(ciphertext, identity_priv)
    return age_decrypt_passphrase(ciphertext, passphrase)


def age_encrypt_passphrase(plaintext: bytes, passphrase: str, work_factor: int = DEFAULT_WORK_FACTOR) -> bytes:
    """Encrypt bytes using the standard age-v1 scrypt passphrase format."""
    if not passphrase:
        raise VaultError("Passphrase cannot be empty.")

    file_key = os.urandom(16)
    raw_salt = os.urandom(16)
    wrap_key = _scrypt_wrap_key(passphrase, raw_salt, work_factor)
    wrapped_key = ChaCha20Poly1305(wrap_key).encrypt(b"\x00" * 12, file_key, b"")

    header_prefix = (
        AGE_VERSION_LINE
        + b"-> scrypt "
        + _b64_nopad_encode(raw_salt)
        + b" "
        + str(work_factor).encode("ascii")
        + b"\n"
        + _b64_nopad_encode(wrapped_key)
        + b"\n"
        + b"---"
    )
    mac_key = _hkdf_sha256(file_key, salt=None, info=AGE_HEADER_INFO, length=32)
    header_mac = hmac.new(mac_key, header_prefix, hashlib.sha256).digest()
    header = header_prefix + b" " + _b64_nopad_encode(header_mac) + b"\n"

    payload_nonce = os.urandom(16)
    payload_key = _hkdf_sha256(file_key, salt=payload_nonce, info=AGE_PAYLOAD_INFO, length=32)
    aead = ChaCha20Poly1305(payload_key)

    chunks: list[bytes] = [header, payload_nonce]
    total = len(plaintext)
    if total == 0:
        chunks.append(aead.encrypt(_chunk_nonce(0, True), b"", b""))
    else:
        offset = 0
        counter = 0
        while offset < total:
            end = min(offset + AGE_CHUNK_SIZE, total)
            is_final = end >= total
            chunks.append(aead.encrypt(_chunk_nonce(counter, is_final), plaintext[offset:end], b""))
            offset = end
            counter += 1

    return b"".join(chunks)


def age_decrypt_passphrase(ciphertext: bytes, passphrase: str) -> bytes:
    """Decrypt bytes encoded in the standard age-v1 scrypt passphrase format."""
    if not passphrase:
        raise VaultError("Passphrase cannot be empty.")
    if not ciphertext.startswith(AGE_VERSION_LINE):
        raise VaultError("Not an age-encryption.org/v1 file.")

    # Locate the MAC line "\n--- <b64>\n"
    mac_marker = ciphertext.find(b"\n--- ")
    if mac_marker == -1:
        raise VaultError("Missing age header MAC terminator.")
    mac_line_end = ciphertext.find(b"\n", mac_marker + 1)
    if mac_line_end == -1:
        raise VaultError("Truncated age header MAC line.")

    header_for_mac = ciphertext[: mac_marker + 4]  # includes "\n---"
    mac_b64 = ciphertext[mac_marker + 5 : mac_line_end]
    expected_mac = _b64_nopad_decode(mac_b64)
    if len(expected_mac) != 32:
        raise VaultError("Invalid age header MAC length.")

    body_lines = ciphertext[len(AGE_VERSION_LINE) : mac_marker].split(b"\n")
    if len(body_lines) != 2:
        raise VaultError("Expected a single scrypt recipient stanza.")
    args = body_lines[0].split(b" ")
    if len(args) != 4 or args[0] != b"->" or args[1] != b"scrypt":
        raise VaultError("Unsupported age recipient stanza.")

    raw_salt = _b64_nopad_decode(args[2])
    if len(raw_salt) != 16:
        raise VaultError("Invalid scrypt salt length.")
    try:
        work_factor = int(args[3].decode("ascii"))
    except ValueError as exc:
        raise VaultError("Invalid scrypt work factor.") from exc
    if not (1 <= work_factor <= AGE_MAX_WORK_FACTOR):
        raise VaultError(f"Scrypt work factor out of range: {work_factor}")

    wrapped_key = _b64_nopad_decode(body_lines[1])
    if len(wrapped_key) != 16 + AGE_TAG_SIZE:
        raise VaultError("Invalid wrapped file key length.")

    wrap_key = _scrypt_wrap_key(passphrase, raw_salt, work_factor)
    try:
        file_key = ChaCha20Poly1305(wrap_key).decrypt(b"\x00" * 12, wrapped_key, b"")
    except InvalidTag as exc:
        raise VaultError("Wrong passphrase or corrupted file.") from exc

    mac_key = _hkdf_sha256(file_key, salt=None, info=AGE_HEADER_INFO, length=32)
    actual_mac = hmac.new(mac_key, header_for_mac, hashlib.sha256).digest()
    if not hmac.compare_digest(actual_mac, expected_mac):
        raise VaultError("Age header MAC verification failed.")

    payload = ciphertext[mac_line_end + 1 :]
    if len(payload) < 16 + AGE_TAG_SIZE:
        raise VaultError("Truncated age STREAM payload.")
    payload_nonce = payload[:16]
    stream_data = payload[16:]

    payload_key = _hkdf_sha256(file_key, salt=payload_nonce, info=AGE_PAYLOAD_INFO, length=32)
    aead = ChaCha20Poly1305(payload_key)

    enc_chunk_size = AGE_CHUNK_SIZE + AGE_TAG_SIZE
    out: list[bytes] = []
    offset = 0
    counter = 0
    total = len(stream_data)

    while offset < total:
        remaining = total - offset
        is_final = remaining <= enc_chunk_size
        end = offset + (remaining if is_final else enc_chunk_size)
        chunk = stream_data[offset:end]
        if len(chunk) < AGE_TAG_SIZE:
            raise VaultError("Truncated age STREAM chunk.")
        try:
            plain = aead.decrypt(_chunk_nonce(counter, is_final), chunk, b"")
        except InvalidTag as exc:
            raise VaultError("Corrupted age STREAM payload.") from exc
        out.append(plain)
        offset = end
        counter += 1

    return b"".join(out)


def _now_iso() -> str:
    return dt.datetime.now(dt.timezone.utc).isoformat(timespec="milliseconds").replace("+00:00", "Z")


def _default_device_id() -> str:
    host = socket.gethostname().strip().lower()
    clean = re.sub(r"[^a-z0-9-]+", "-", host).strip("-")
    return clean[:24] if clean else "desktop"


def _resolve_vault_dir(override: str | None = None) -> Path:
    raw = override or os.environ.get("JOURNAL_VAULT_DIR") or str(DEFAULT_VAULT_DIR)
    return Path(os.path.expanduser(raw)).resolve()


def _atomic_write_bytes(target: Path, data: bytes) -> None:
    target.parent.mkdir(parents=True, exist_ok=True)
    tmp_path = target.with_name(f".{target.stem}.{uuid.uuid4().hex[:8]}.tmp")
    fd = os.open(tmp_path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    try:
        with os.fdopen(fd, "wb") as handle:
            handle.write(data)
            handle.flush()
            os.fsync(handle.fileno())
        os.replace(tmp_path, target)
    except Exception:
        try:
            tmp_path.unlink(missing_ok=True)
        except OSError:
            pass
        raise


def _ensure_stignore(vault_dir: Path) -> None:
    stignore = vault_dir / STIGNORE_FILENAME
    if not stignore.exists():
        stignore.write_text("*.tmp\n", encoding="utf-8")


def _list_entry_files(vault_dir: Path) -> list[Path]:
    entries_dir = vault_dir / ENTRIES_DIRNAME
    if not entries_dir.exists():
        return []
    files: list[Path] = []
    for p in entries_dir.iterdir():
        if p.is_file() and (p.name.endswith(".age") or "sync-conflict" in p.name):
            files.append(p)
    return sorted(files, key=lambda x: x.name)


def _verify_canary(vault_dir: Path, passphrase: str) -> dict[str, Any]:
    meta_path = vault_dir / META_FILENAME
    if not meta_path.is_file():
        raise VaultError("Vault is not initialized yet.")
    raw = age_decrypt_passphrase(meta_path.read_bytes(), passphrase)
    try:
        meta = json.loads(raw.decode("utf-8"))
    except Exception as exc:
        raise VaultError("Corrupted vault metadata.") from exc
    if meta.get("magic") != VAULT_MAGIC:
        raise VaultError("Unrecognized vault metadata.")
    return meta


def _load_key_pair(vault_dir: Path, passphrase: str) -> tuple[bytes, bytes, dict[str, Any]]:
    """Verify passphrase and return (x25519_priv, x25519_pub, meta). Runs scrypt ONLY ONCE."""
    key_path = vault_dir / KEY_FILENAME
    if key_path.is_file():
        raw = age_decrypt_passphrase(key_path.read_bytes(), passphrase)
        try:
            key_doc = json.loads(raw.decode("utf-8"))
        except Exception as exc:
            raise VaultError("Corrupted vault key file.") from exc
        if key_doc.get("magic") != KEY_MAGIC:
            raise VaultError("Unrecognized vault key file.")
        priv = base64.b64decode(key_doc["x25519Priv"])
        pub = base64.b64decode(key_doc["x25519Pub"])
        if len(priv) != 32 or len(pub) != 32:
            raise VaultError("Invalid X25519 key length in vault key file.")
        return priv, pub, key_doc
    raise VaultError("Vault key file not found.")


def _verify_and_get_key(vault_dir: Path, passphrase: str) -> tuple[bytes | None, bytes | None, dict[str, Any]]:
    """Returns (x25519_priv, x25519_pub, meta) using vault.key.age when present, else legacy canary."""
    key_path = vault_dir / KEY_FILENAME
    if key_path.is_file():
        priv, pub, key_doc = _load_key_pair(vault_dir, passphrase)
        return priv, pub, key_doc
    meta = _verify_canary(vault_dir, passphrase)
    return None, None, meta


def _parse_revision(raw_bytes: bytes, source_name: str) -> dict[str, Any]:
    try:
        rec = json.loads(raw_bytes.decode("utf-8"))
    except Exception as exc:
        raise VaultError(f"Corrupted JSON in entry {source_name}.") from exc
    if not isinstance(rec, dict) or not rec.get("entryId"):
        raise VaultError(f"Invalid record structure in entry {source_name}.")
    return {
        "v": int(rec.get("v", 1)),
        "op": str(rec.get("op", "create")),
        "entryId": str(rec["entryId"]),
        "revId": str(rec.get("revId", "")),
        "deviceId": str(rec.get("deviceId", "")),
        "updatedAt": str(rec.get("updatedAt", "")),
        "title": str(rec.get("title", "")),
        "body": str(rec.get("body", "")),
        "tags": [str(t) for t in (rec.get("tags") or []) if str(t).strip()],
        "file": source_name,
    }


def _revision_sort_key(rec: dict[str, Any]) -> tuple[str, str, str]:
    return (rec.get("updatedAt", ""), rec.get("deviceId", ""), rec.get("revId", ""))


def _load_all_revisions(
    vault_dir: Path,
    passphrase: str,
    identity_priv: bytes | None = None,
) -> tuple[dict[str, list[dict[str, Any]]], int]:
    grouped: dict[str, list[dict[str, Any]]] = {}
    skipped = 0
    for path in _list_entry_files(vault_dir):
        try:
            plain = age_decrypt_auto(path.read_bytes(), passphrase, identity_priv)
            rec = _parse_revision(plain, path.name)
            grouped.setdefault(rec["entryId"], []).append(rec)
        except VaultError:
            skipped += 1
    for recs in grouped.values():
        recs.sort(key=_revision_sort_key, reverse=True)
    return grouped, skipped


def _merge_entries(grouped: dict[str, list[dict[str, Any]]]) -> list[dict[str, Any]]:
    entries: list[dict[str, Any]] = []
    for entry_id, recs in grouped.items():
        if not recs:
            continue
        winner = recs[0]
        if winner.get("op") == "delete":
            continue
        # Detect concurrent multi-device revisions (helps surface conflicts transparently)
        distinct_devices = {r.get("deviceId", "") for r in recs if r.get("op") != "delete"}
        entries.append(
            {
                "entryId": entry_id,
                "revId": winner["revId"],
                "deviceId": winner["deviceId"],
                "updatedAt": winner["updatedAt"],
                "createdAt": recs[-1]["updatedAt"],
                "title": winner["title"],
                "body": winner["body"],
                "tags": winner["tags"],
                "revisionCount": len(recs),
                "hasMultiDeviceVersions": len(distinct_devices) > 1,
            }
        )
    entries.sort(key=lambda e: (e.get("updatedAt", ""), e.get("entryId", "")), reverse=True)
    return entries


def cmd_status(req: dict[str, Any]) -> dict[str, Any]:
    vault_dir = _resolve_vault_dir(req.get("vaultDir"))
    initialized = (vault_dir / META_FILENAME).is_file()
    count = len(_list_entry_files(vault_dir)) if initialized else 0
    return {
        "ok": True,
        "initialized": initialized,
        "vaultDir": str(vault_dir),
        "entryFileCount": count,
    }


def cmd_init(req: dict[str, Any]) -> dict[str, Any]:
    vault_dir = _resolve_vault_dir(req.get("vaultDir"))
    passphrase = str(req.get("passphrase", ""))
    work_factor = int(req.get("workFactor", DEFAULT_WORK_FACTOR))
    if len(passphrase) < 4:
        raise VaultError("Passphrase must be at least 4 characters.")

    meta_path = vault_dir / META_FILENAME
    if meta_path.is_file():
        raise VaultError("Vault is already initialized.")

    (vault_dir / ENTRIES_DIRNAME).mkdir(parents=True, exist_ok=True)
    _ensure_stignore(vault_dir)

    now = _now_iso()
    meta = {
        "v": 1,
        "magic": VAULT_MAGIC,
        "createdAt": now,
    }
    encrypted_meta = age_encrypt_passphrase(
        json.dumps(meta, separators=(",", ":")).encode("utf-8"),
        passphrase,
        work_factor=work_factor,
    )
    priv_raw, pub_raw = generate_x25519_keypair()
    key_doc = {
        "v": 1,
        "magic": KEY_MAGIC,
        "createdAt": now,
        "x25519Priv": base64.b64encode(priv_raw).decode("ascii"),
        "x25519Pub": base64.b64encode(pub_raw).decode("ascii"),
    }
    encrypted_key = age_encrypt_passphrase(
        json.dumps(key_doc, separators=(",", ":")).encode("utf-8"),
        passphrase,
        work_factor=work_factor,
    )
    _atomic_write_bytes(meta_path, encrypted_meta)
    _atomic_write_bytes(vault_dir / KEY_FILENAME, encrypted_key)
    return {
        "ok": True,
        "initialized": True,
        "hasMasterKey": True,
        "vaultDir": str(vault_dir),
        "entries": [],
        "entryFileCount": 0,
    }


def cmd_ensure_key(req: dict[str, Any]) -> dict[str, Any]:
    """Upgrade an existing v1 vault by creating write-once vault.key.age (leaves vault.meta.age untouched)."""
    vault_dir = _resolve_vault_dir(req.get("vaultDir"))
    passphrase = str(req.get("passphrase", ""))
    work_factor = int(req.get("workFactor", DEFAULT_WORK_FACTOR))
    _verify_canary(vault_dir, passphrase)
    key_path = vault_dir / KEY_FILENAME
    if key_path.is_file():
        return {"ok": True, "created": False, "vaultDir": str(vault_dir)}
    priv_raw, pub_raw = generate_x25519_keypair()
    key_doc = {
        "v": 1,
        "magic": KEY_MAGIC,
        "createdAt": _now_iso(),
        "x25519Priv": base64.b64encode(priv_raw).decode("ascii"),
        "x25519Pub": base64.b64encode(pub_raw).decode("ascii"),
    }
    encrypted_key = age_encrypt_passphrase(
        json.dumps(key_doc, separators=(",", ":")).encode("utf-8"),
        passphrase,
        work_factor=work_factor,
    )
    _atomic_write_bytes(key_path, encrypted_key)
    return {"ok": True, "created": True, "vaultDir": str(vault_dir)}


def cmd_unlock(req: dict[str, Any]) -> dict[str, Any]:
    vault_dir = _resolve_vault_dir(req.get("vaultDir"))
    passphrase = str(req.get("passphrase", ""))
    priv, _pub, meta = _verify_and_get_key(vault_dir, passphrase)
    grouped, skipped = _load_all_revisions(vault_dir, passphrase, priv)
    entries = _merge_entries(grouped)
    return {
        "ok": True,
        "vaultDir": str(vault_dir),
        "createdAt": meta.get("createdAt", ""),
        "hasMasterKey": priv is not None,
        "entries": entries,
        "skippedFiles": skipped,
        "entryFileCount": len(_list_entry_files(vault_dir)),
    }


def cmd_save(req: dict[str, Any]) -> dict[str, Any]:
    vault_dir = _resolve_vault_dir(req.get("vaultDir"))
    passphrase = str(req.get("passphrase", ""))
    work_factor = int(req.get("workFactor", DEFAULT_WORK_FACTOR))
    _priv, pub, _meta = _verify_and_get_key(vault_dir, passphrase)

    entry_id = str(req.get("entryId") or "").strip() or str(uuid.uuid4())
    op = str(req.get("op") or ("update" if req.get("entryId") else "create"))
    if op not in ("create", "update", "delete"):
        raise VaultError(f"Unsupported operation: {op}")

    title = str(req.get("title", "")).strip()
    body = str(req.get("body", ""))
    tags_raw = req.get("tags") or []
    tags = [str(t).strip() for t in tags_raw if str(t).strip()]
    device_id = str(req.get("deviceId") or _default_device_id())
    updated_at = str(req.get("updatedAt") or _now_iso())
    rev_id = str(uuid.uuid4())

    record = {
        "v": 1,
        "op": op,
        "entryId": entry_id,
        "revId": rev_id,
        "deviceId": device_id,
        "updatedAt": updated_at,
        "title": title,
        "body": body,
        "tags": tags,
    }
    filename = f"{uuid.uuid4()}.age"
    target = vault_dir / ENTRIES_DIRNAME / filename
    plaintext = json.dumps(record, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    if pub is not None:
        encrypted = age_encrypt_x25519(plaintext, pub)
    else:
        encrypted = age_encrypt_passphrase(plaintext, passphrase, work_factor=work_factor)
    _atomic_write_bytes(target, encrypted)
    _ensure_stignore(vault_dir)

    return {
        "ok": True,
        "file": filename,
        "record": record,
    }


def cmd_delete(req: dict[str, Any]) -> dict[str, Any]:
    entry_id = str(req.get("entryId") or "").strip()
    if not entry_id:
        raise VaultError("Missing entryId.")
    tombstone_req = dict(req)
    tombstone_req["op"] = "delete"
    tombstone_req["entryId"] = entry_id
    tombstone_req["title"] = ""
    tombstone_req["body"] = ""
    tombstone_req["tags"] = []
    return cmd_save(tombstone_req)


def cmd_versions(req: dict[str, Any]) -> dict[str, Any]:
    vault_dir = _resolve_vault_dir(req.get("vaultDir"))
    passphrase = str(req.get("passphrase", ""))
    entry_id = str(req.get("entryId") or "").strip()
    if not entry_id:
        raise VaultError("Missing entryId.")
    priv, _pub, _meta = _verify_and_get_key(vault_dir, passphrase)
    grouped, _ = _load_all_revisions(vault_dir, passphrase, priv)
    return {
        "ok": True,
        "entryId": entry_id,
        "versions": grouped.get(entry_id, []),
    }


def _list_todo_files(vault_dir: Path) -> list[Path]:
    todos_dir = vault_dir / TODO_DIRNAME
    if not todos_dir.exists():
        return []
    files: list[Path] = []
    for p in todos_dir.iterdir():
        if p.is_file() and (p.name.endswith(".age") or "sync-conflict" in p.name):
            files.append(p)
    return sorted(files, key=lambda x: x.name)


def _load_todo_key_pair(vault_dir: Path, passphrase: str) -> tuple[bytes, bytes, dict[str, Any]]:
    key_path = vault_dir / TODO_KEY_FILENAME
    if not key_path.is_file():
        raise VaultError("Todo vault is not initialized yet.")
    raw = age_decrypt_passphrase(key_path.read_bytes(), passphrase)
    try:
        doc = json.loads(raw.decode("utf-8"))
    except Exception as exc:
        raise VaultError("Corrupted todo key file.") from exc
    if doc.get("magic") != TODO_KEY_MAGIC:
        raise VaultError("Unrecognized todo key file.")
    priv = base64.b64decode(doc["x25519Priv"])
    pub = base64.b64decode(doc["x25519Pub"])
    if len(priv) != 32 or len(pub) != 32:
        raise VaultError("Invalid X25519 key length in todo key file.")
    return priv, pub, doc


def _parse_todo_revision(raw_bytes: bytes, source_name: str) -> dict[str, Any]:
    try:
        rec = json.loads(raw_bytes.decode("utf-8"))
    except Exception as exc:
        raise VaultError(f"Corrupted JSON in todo {source_name}.") from exc
    if not isinstance(rec, dict) or not rec.get("todoId"):
        raise VaultError(f"Invalid record structure in todo {source_name}.")
    return {
        "v": int(rec.get("v", 1)),
        "op": str(rec.get("op", "create")),
        "todoId": str(rec["todoId"]),
        "revId": str(rec.get("revId", "")),
        "deviceId": str(rec.get("deviceId", "")),
        "updatedAt": str(rec.get("updatedAt", "")),
        "category": str(rec.get("category", "General")).strip() or "General",
        "text": str(rec.get("text", "")),
        "done": bool(rec.get("done", False)),
        "order": int(rec.get("order", 0)),
        "file": source_name,
    }


def _load_all_todo_revisions(vault_dir: Path, identity_priv: bytes) -> tuple[dict[str, list[dict[str, Any]]], int]:
    grouped: dict[str, list[dict[str, Any]]] = {}
    skipped = 0
    for path in _list_todo_files(vault_dir):
        try:
            plain = age_decrypt_x25519(path.read_bytes(), identity_priv)
            rec = _parse_todo_revision(plain, path.name)
            grouped.setdefault(rec["todoId"], []).append(rec)
        except VaultError:
            skipped += 1
    for recs in grouped.values():
        recs.sort(key=_revision_sort_key, reverse=True)
    return grouped, skipped


def _merge_todos(grouped: dict[str, list[dict[str, Any]]]) -> tuple[list[dict[str, Any]], list[str]]:
    todos: list[dict[str, Any]] = []
    cat_order: dict[str, int] = {}
    for todo_id, recs in grouped.items():
        if not recs:
            continue
        winner = recs[0]
        if winner.get("op") == "delete":
            continue
        cat = winner["category"]
        if winner.get("op") == "category":
            order_val = int(winner["order"])
            if cat not in cat_order or order_val < cat_order[cat]:
                cat_order[cat] = order_val
            continue
        if cat not in cat_order:
            cat_order[cat] = 100000 + int(winner["order"])
        todos.append(
            {
                "todoId": todo_id,
                "revId": winner["revId"],
                "deviceId": winner["deviceId"],
                "updatedAt": winner["updatedAt"],
                "category": cat,
                "text": winner["text"],
                "done": bool(winner["done"]),
                "order": int(winner["order"]),
            }
        )
    todos.sort(key=lambda t: (1 if t["done"] else 0, t["order"], t["updatedAt"], t["todoId"]))
    cats = sorted(cat_order.keys(), key=lambda c: (cat_order[c], c.lower()))
    if "General" not in cats:
        cats.insert(0, "General")
    return todos, cats


def _matches_journal_passphrase(vault_dir: Path, passphrase: str) -> bool:
    for fname in (KEY_FILENAME, META_FILENAME):
        p = vault_dir / fname
        if p.is_file():
            try:
                age_decrypt_passphrase(p.read_bytes(), passphrase)
                return True
            except VaultError:
                return False
    return False


def cmd_todo_status(req: dict[str, Any]) -> dict[str, Any]:
    vault_dir = _resolve_vault_dir(req.get("vaultDir"))
    initialized = (vault_dir / TODO_KEY_FILENAME).is_file()
    count = len(_list_todo_files(vault_dir)) if initialized else 0
    return {
        "ok": True,
        "initialized": initialized,
        "vaultDir": str(vault_dir),
        "todoFileCount": count,
    }


def cmd_todo_init(req: dict[str, Any]) -> dict[str, Any]:
    vault_dir = _resolve_vault_dir(req.get("vaultDir"))
    passphrase = str(req.get("passphrase", ""))
    work_factor = int(req.get("workFactor", DEFAULT_WORK_FACTOR))
    if len(passphrase) < 4:
        raise VaultError("Todo password must be at least 4 characters.")
    key_path = vault_dir / TODO_KEY_FILENAME
    if key_path.is_file():
        raise VaultError("Todo vault is already initialized.")
    if _matches_journal_passphrase(vault_dir, passphrase):
        raise VaultError("Todo password must be different from your Journal password.")

    (vault_dir / TODO_DIRNAME).mkdir(parents=True, exist_ok=True)
    _ensure_stignore(vault_dir)

    priv_raw, pub_raw = generate_x25519_keypair()
    doc = {
        "v": 1,
        "magic": TODO_KEY_MAGIC,
        "createdAt": _now_iso(),
        "x25519Priv": base64.b64encode(priv_raw).decode("ascii"),
        "x25519Pub": base64.b64encode(pub_raw).decode("ascii"),
    }
    encrypted = age_encrypt_passphrase(
        json.dumps(doc, separators=(",", ":")).encode("utf-8"),
        passphrase,
        work_factor=work_factor,
    )
    _atomic_write_bytes(key_path, encrypted)
    return {
        "ok": True,
        "initialized": True,
        "vaultDir": str(vault_dir),
        "todos": [],
        "categories": ["General"],
        "todoFileCount": 0,
    }


def cmd_todo_unlock(req: dict[str, Any]) -> dict[str, Any]:
    vault_dir = _resolve_vault_dir(req.get("vaultDir"))
    passphrase = str(req.get("passphrase", ""))
    priv, _pub, _doc = _load_todo_key_pair(vault_dir, passphrase)
    grouped, skipped = _load_all_todo_revisions(vault_dir, priv)
    todos, cats = _merge_todos(grouped)
    return {
        "ok": True,
        "vaultDir": str(vault_dir),
        "todos": todos,
        "categories": cats,
        "skippedFiles": skipped,
        "todoFileCount": len(_list_todo_files(vault_dir)),
    }


def _write_todo_record(
    vault_dir: Path,
    pub: bytes,
    *,
    todo_id: str,
    op: str,
    category: str,
    text: str,
    done: bool,
    order: int,
    device_id: str,
    updated_at: str,
) -> tuple[str, dict[str, Any]]:
    record = {
        "v": 1,
        "op": op,
        "todoId": todo_id,
        "revId": str(uuid.uuid4()),
        "deviceId": device_id,
        "updatedAt": updated_at,
        "category": category.strip() or "General",
        "text": text,
        "done": bool(done),
        "order": int(order),
    }
    filename = f"{uuid.uuid4()}.age"
    target = vault_dir / TODO_DIRNAME / filename
    plaintext = json.dumps(record, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    encrypted = age_encrypt_x25519(plaintext, pub)
    _atomic_write_bytes(target, encrypted)
    _ensure_stignore(vault_dir)
    return filename, record


def cmd_todo_save(req: dict[str, Any]) -> dict[str, Any]:
    vault_dir = _resolve_vault_dir(req.get("vaultDir"))
    passphrase = str(req.get("passphrase", ""))
    _priv, pub, _doc = _load_todo_key_pair(vault_dir, passphrase)

    todo_id = str(req.get("todoId") or "").strip() or str(uuid.uuid4())
    op = str(req.get("op") or ("update" if req.get("todoId") else "create"))
    if op not in ("create", "update", "delete", "category"):
        raise VaultError(f"Unsupported todo operation: {op}")

    filename, record = _write_todo_record(
        vault_dir,
        pub,
        todo_id=todo_id,
        op=op,
        category=str(req.get("category", "General")),
        text=str(req.get("text", "")),
        done=bool(req.get("done", False)),
        order=int(req.get("order", 0)),
        device_id=str(req.get("deviceId") or _default_device_id()),
        updated_at=str(req.get("updatedAt") or _now_iso()),
    )
    return {"ok": True, "file": filename, "record": record}


def cmd_todo_delete(req: dict[str, Any]) -> dict[str, Any]:
    todo_id = str(req.get("todoId") or "").strip()
    if not todo_id:
        raise VaultError("Missing todoId.")
    tombstone = dict(req)
    tombstone["op"] = "delete"
    tombstone["todoId"] = todo_id
    tombstone["text"] = ""
    tombstone["done"] = False
    return cmd_todo_save(tombstone)


def cmd_todo_import_md(req: dict[str, Any]) -> dict[str, Any]:
    vault_dir = _resolve_vault_dir(req.get("vaultDir"))
    passphrase = str(req.get("passphrase", ""))
    md_path = Path(os.path.expanduser(str(req.get("mdPath") or "~/.local/share/todo.md")))
    if not md_path.is_file():
        raise VaultError(f"Markdown todo file not found: {md_path}")
    _priv, pub, _doc = _load_todo_key_pair(vault_dir, passphrase)

    raw = md_path.read_text(encoding="utf-8")
    categories_only = bool(req.get("categoriesOnly", False))
    current_cat = "General"
    cat_idx = 0
    seen_cats: set[str] = set()
    order_by_cat: dict[str, int] = {}
    device_id = str(req.get("deviceId") or _default_device_id())
    imported = 0
    imported_cats = 0
    for line in raw.splitlines():
        hm = re.match(r"^#\s+(.+)$", line)
        if hm:
            current_cat = hm.group(1).strip() or "General"
            if current_cat not in seen_cats:
                seen_cats.add(current_cat)
                _write_todo_record(
                    vault_dir,
                    pub,
                    todo_id=f"cat:{current_cat}",
                    op="category",
                    category=current_cat,
                    text="",
                    done=False,
                    order=cat_idx,
                    device_id=device_id,
                    updated_at=_now_iso(),
                )
                cat_idx += 1
                imported_cats += 1
            continue
        if categories_only:
            continue
        tm = re.match(r"^-\s+\[(.)\]\s+(.+)$", line)
        if tm:
            done = tm.group(1).lower() == "x"
            text = tm.group(2).strip()
            if not text:
                continue
            idx = order_by_cat.get(current_cat, 0)
            order_by_cat[current_cat] = idx + 1
            _write_todo_record(
                vault_dir,
                pub,
                todo_id=str(uuid.uuid4()),
                op="create",
                category=current_cat,
                text=text,
                done=done,
                order=idx,
                device_id=device_id,
                updated_at=_now_iso(),
            )
            imported += 1

    return {"ok": True, "imported": imported, "importedCategories": imported_cats, "source": str(md_path)}


COMMANDS = {
    "status": cmd_status,
    "init": cmd_init,
    "ensure_key": cmd_ensure_key,
    "unlock": cmd_unlock,
    "save": cmd_save,
    "delete": cmd_delete,
    "versions": cmd_versions,
    "todo_status": cmd_todo_status,
    "todo_init": cmd_todo_init,
    "todo_unlock": cmd_todo_unlock,
    "todo_save": cmd_todo_save,
    "todo_delete": cmd_todo_delete,
    "todo_import_md": cmd_todo_import_md,
}


def dispatch(req: dict[str, Any]) -> dict[str, Any]:
    cmd = str(req.get("cmd") or "").strip()
    handler = COMMANDS.get(cmd)
    if handler is None:
        return {"ok": False, "error": f"Unknown command: {cmd}"}
    try:
        return handler(req)
    except VaultError as exc:
        return {"ok": False, "error": str(exc)}
    except Exception as exc:
        return {"ok": False, "error": f"Unexpected error: {exc}"}


def main() -> int:
    raw = sys.stdin.read().strip()
    if not raw:
        sys.stdout.write(json.dumps({"ok": False, "error": "Empty request."}) + "\n")
        return 1
    try:
        req = json.loads(raw)
    except json.JSONDecodeError as exc:
        sys.stdout.write(json.dumps({"ok": False, "error": f"Invalid JSON: {exc}"}) + "\n")
        return 1
    if not isinstance(req, dict):
        sys.stdout.write(json.dumps({"ok": False, "error": "Request must be a JSON object."}) + "\n")
        return 1

    resp = dispatch(req)
    sys.stdout.write(json.dumps(resp, ensure_ascii=False) + "\n")
    return 0 if resp.get("ok") else 1


if __name__ == "__main__":
    raise SystemExit(main())
