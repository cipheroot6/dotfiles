import unittest

from first_export_continuation_evidence import SUBMISSION_FIELDS, loss_terminal


class LossTerminalTests(unittest.TestCase):
    def setUp(self):
        self.old = {field: str(i + 1) for i, field in enumerate(SUBMISSION_FIELDS)}

    def receipt(self, result, **extra):
        return dict(self.old, kind='test body', phase='result', result=result, **extra)

    def test_requires_exact_native_receipt(self):
        self.assertEqual(loss_terminal([], self.old, '9'), [])
        committed = self.receipt('3', mode='1', commit_id='0')
        self.assertEqual(loss_terminal([committed], self.old, '9'), [committed])
        self.assertEqual(loss_terminal([dict(committed, buffer='different')], self.old, '9'), [])
        self.assertEqual(loss_terminal([dict(committed, mode='2')], self.old, '9'), [])

    def test_failure_requires_cleanup_and_old_identity(self):
        old_fields = {'old_' + key: value for key, value in self.old.items()}
        failed = self.receipt('2', cleanup='9', **old_fields)
        self.assertEqual(loss_terminal([failed], self.old, '9'), [failed])
        self.assertEqual(loss_terminal([dict(failed, cleanup='8')], self.old, '9'), [])
        self.assertEqual(loss_terminal([dict(failed, old_buffer='different')], self.old, '9'), [])


if __name__ == '__main__':
    unittest.main()
