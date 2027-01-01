"""A pinned source is fetched from its mirror, then from its repository, and a failed fetch does not block the next build."""
import contextlib
import importlib.util
import io
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location('build_boot_runtime', ROOT / 'scripts/build-boot-runtime.py')
RUNTIME = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(RUNTIME)


def git(path, *arguments):
    return subprocess.check_output(['git', '-C', str(path), '-c', 'user.name=test', '-c', 'user.email=test@example.invalid',
                                    '-c', 'commit.gpgsign=false', *arguments], text=True).strip()


class SourceCheckout(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.repository = self.source('repository')
        self.mirror = self.root / 'mirror'
        subprocess.run(['git', 'clone', '-q', str(self.repository), str(self.mirror)], check=True)
        self.commit = git(self.repository, 'rev-parse', 'HEAD')
        self.missing = self.root / 'missing'
        self.path = self.root / 'cache/mesa-work'

    def source(self, name):
        path = self.root / name
        subprocess.run(['git', 'init', '-q', str(path)], check=True)
        (path / 'file').write_text('pinned\n')
        git(path, 'add', 'file')
        git(path, 'commit', '-q', '-m', 'pinned')
        return path

    def pin(self, repository, mirror=None):
        pin = {'repository': str(repository), 'commit': self.commit}
        return {**pin, 'mirror': str(mirror)} if mirror else pin

    def checkout(self, pin):
        """The result of checkout and the sources it asked, in order."""
        asked, run = [], RUNTIME.run

        def record(*command, **kwargs):
            if 'fetch' in command:
                asked.append(command[-2])
            run(*command, **kwargs)

        with mock.patch.object(RUNTIME, 'run', record), contextlib.redirect_stderr(io.StringIO()):
            return RUNTIME.checkout(self.path, pin), asked

    def assert_complete(self):
        self.assertEqual(git(self.path, 'rev-parse', 'HEAD'), self.commit)
        self.assertEqual((self.path / 'file').read_text(), 'pinned\n')
        self.assertEqual([entry.name for entry in self.path.parent.iterdir()], [self.path.name])

    def test_a_working_mirror_is_the_only_source_asked(self):
        self.assertEqual(self.checkout(self.pin(self.repository, self.mirror)), (True, [str(self.mirror)]))
        self.assert_complete()

    def test_the_repository_replaces_an_unreachable_mirror(self):
        self.assertEqual(self.checkout(self.pin(self.repository, self.missing)),
                         (True, [str(self.missing), str(self.repository)]))
        self.assert_complete()

    def test_a_pin_without_a_mirror_uses_its_repository(self):
        self.assertEqual(self.checkout(self.pin(self.repository)), (True, [str(self.repository)]))
        self.assert_complete()

    def test_a_failed_fetch_leaves_nothing_and_the_next_build_succeeds(self):
        with self.assertRaisesRegex(SystemExit, 'no source could supply'):
            self.checkout(self.pin(self.missing, self.missing))
        self.assertEqual(list(self.path.parent.iterdir()), [])
        self.assertTrue(self.checkout(self.pin(self.repository))[0])
        self.assert_complete()

    def test_the_empty_repository_of_an_older_failed_build_is_replaced(self):
        subprocess.run(['git', 'init', '-q', str(self.path)], check=True)
        self.assertTrue(self.checkout(self.pin(self.repository))[0])
        self.assert_complete()

    def test_a_complete_checkout_is_reused_with_its_changes(self):
        self.checkout(self.pin(self.repository))
        (self.path / 'file').write_text('patched\n')
        self.assertEqual(self.checkout(self.pin(self.missing)), (False, []))
        self.assertEqual((self.path / 'file').read_text(), 'patched\n')

    def test_other_revisions_and_files_are_preserved(self):
        self.checkout(self.pin(self.repository))
        git(self.path, 'commit', '-q', '--allow-empty', '-m', 'local')
        with self.assertRaisesRegex(SystemExit, 'differs from its pin'):
            self.checkout(self.pin(self.repository))
        self.path = self.root / 'cache/unborn'
        subprocess.run(['git', 'init', '-q', str(self.path)], check=True)
        (self.path / 'notes').write_text('mine\n')
        with self.assertRaises(subprocess.CalledProcessError), contextlib.redirect_stderr(io.StringIO()):
            self.checkout(self.pin(self.repository))
        self.assertEqual((self.path / 'notes').read_text(), 'mine\n')


if __name__ == '__main__':
    unittest.main()
