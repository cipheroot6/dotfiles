import sys
import tempfile
import unittest
from pathlib import Path

BIN_DIR = Path(__file__).resolve().parent.parent / "bin"
if str(BIN_DIR) not in sys.path:
    sys.path.insert(0, str(BIN_DIR))

import journal_vault  # noqa: E402


class TestAgeScrypt(unittest.TestCase):
    def test_roundtrip_empty_small_and_multichunk(self):
        pw = "correct-horse-battery-staple"
        for payload in (b"", b"hello journal", b"x" * (65536 * 2 + 123)):
            ct = journal_vault.age_encrypt_passphrase(payload, pw, work_factor=10)
            self.assertTrue(ct.startswith(b"age-encryption.org/v1\n-> scrypt "))
            pt = journal_vault.age_decrypt_passphrase(ct, pw)
            self.assertEqual(pt, payload)

    def test_wrong_passphrase_rejected(self):
        ct = journal_vault.age_encrypt_passphrase(b"secret", "right-pass", work_factor=10)
        with self.assertRaises(journal_vault.VaultError):
            journal_vault.age_decrypt_passphrase(ct, "wrong-pass")

    def test_tampered_ciphertext_rejected(self):
        ct = bytearray(journal_vault.age_encrypt_passphrase(b"secret", "pass", work_factor=10))
        ct[-1] ^= 0xFF
        with self.assertRaises(journal_vault.VaultError):
            journal_vault.age_decrypt_passphrase(bytes(ct), "pass")


class TestJournalVault(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.vault_dir = str(Path(self.tmp.name) / ".vault")
        self.pw = "super-secret-pass"
        self.wf = 10  # fast scrypt for tests

    def tearDown(self):
        self.tmp.cleanup()

    def _call(self, payload):
        req = dict(payload)
        req["vaultDir"] = self.vault_dir
        return journal_vault.dispatch(req)

    def test_status_init_and_wrong_password(self):
        st = self._call({"cmd": "status"})
        self.assertTrue(st["ok"])
        self.assertFalse(st["initialized"])

        init = self._call({"cmd": "init", "passphrase": self.pw, "workFactor": self.wf})
        self.assertTrue(init["ok"])
        self.assertTrue((Path(self.vault_dir) / ".stignore").is_file())
        self.assertTrue((Path(self.vault_dir) / "vault.meta.age").is_file())

        bad = self._call({"cmd": "unlock", "passphrase": "nope"})
        self.assertFalse(bad["ok"])

        good = self._call({"cmd": "unlock", "passphrase": self.pw})
        self.assertTrue(good["ok"])
        self.assertEqual(good["entries"], [])

    def test_uuid_filenames_and_conflict_free_lww_merge(self):
        self._call({"cmd": "init", "passphrase": self.pw, "workFactor": self.wf})

        created = self._call({
            "cmd": "save",
            "passphrase": self.pw,
            "workFactor": self.wf,
            "title": "First",
            "body": "Written on laptop",
            "tags": ["daily"],
            "deviceId": "laptop",
            "updatedAt": "2026-12-31T10:00:00.000Z",
        })
        self.assertTrue(created["ok"])
        self.assertRegex(created["file"], journal_vault.UUID_RE)
        entry_id = created["record"]["entryId"]

        # Simulate offline concurrent edits from laptop and phone
        edit_phone = self._call({
            "cmd": "save",
            "passphrase": self.pw,
            "workFactor": self.wf,
            "entryId": entry_id,
            "op": "update",
            "title": "First (phone)",
            "body": "Edited offline on phone",
            "deviceId": "phone",
            "updatedAt": "2026-12-31T10:05:00.000Z",
        })
        edit_laptop = self._call({
            "cmd": "save",
            "passphrase": self.pw,
            "workFactor": self.wf,
            "entryId": entry_id,
            "op": "update",
            "title": "First (laptop)",
            "body": "Edited offline on laptop earlier",
            "deviceId": "laptop",
            "updatedAt": "2026-12-31T10:03:00.000Z",
        })
        self.assertNotEqual(created["file"], edit_phone["file"])
        self.assertNotEqual(edit_phone["file"], edit_laptop["file"])

        # Unlock resolves deterministically to phone's newer revision & flags multi-device versions
        unlocked = self._call({"cmd": "unlock", "passphrase": self.pw})
        self.assertTrue(unlocked["ok"])
        self.assertEqual(len(unlocked["entries"]), 1)
        entry = unlocked["entries"][0]
        self.assertEqual(entry["title"], "First (phone)")
        self.assertEqual(entry["revisionCount"], 3)
        self.assertTrue(entry["hasMultiDeviceVersions"])

        versions = self._call({"cmd": "versions", "passphrase": self.pw, "entryId": entry_id})
        self.assertEqual(len(versions["versions"]), 3)
        self.assertEqual(versions["versions"][0]["deviceId"], "phone")

        # Delete writes a tombstone instead of mutating old files
        deleted = self._call({
            "cmd": "delete",
            "passphrase": self.pw,
            "workFactor": self.wf,
            "entryId": entry_id,
            "deviceId": "laptop",
            "updatedAt": "2026-12-31T10:10:00.000Z",
        })
        self.assertTrue(deleted["ok"])
        unlocked_after = self._call({"cmd": "unlock", "passphrase": self.pw})
        self.assertEqual(unlocked_after["entries"], [])
        self.assertEqual(unlocked_after["entryFileCount"], 4)


if __name__ == "__main__":
    unittest.main()
