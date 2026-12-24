#!/usr/bin/env python3
"""Check the boot policy and launch jobs in the generated AutoLogin addon."""
from pathlib import Path
import plistlib
import runpy
import subprocess
import sys
import tempfile
import unittest

SCRIPTS = Path(__file__).resolve().parents[2] / 'scripts'
BASE = 'Library/Application Support/UniXNU/AutoLogin/'


class AutoLoginAddonTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        codec = runpy.run_path(str(SCRIPTS / 'addon-add-dir.py'))
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / 'input.bin'
            output = Path(directory) / 'output.bin'
            codec['write'](source, [('existing', 0o644, b'keep')])
            subprocess.run([sys.executable, SCRIPTS / 'make-macos-autologin-addon.py', source, output,
                            '--user', 'admin', '--password-stdin'], input=b'fixture\n',
                           stdout=subprocess.DEVNULL, check=True)
            cls.files = {name: (mode, body) for name, mode, body in codec['read'](output)}
        cls.installer = cls.files[BASE + 'install.sh'][1].decode()

    def test_preserve_display_timeout(self):
        for line in self.installer.splitlines():
            self.assertNotIn('displaysleep', line)
        self.assertIn('/usr/bin/pmset -a sleep 0', self.installer)

    def test_preserve_screensaver_timeout(self):
        for line in self.installer.splitlines():
            self.assertNotIn('write com.apple.screensaver idleTime', line)

    def test_autologin_files(self):
        self.assertEqual(self.files['existing'], (0o644, b'keep'))
        self.assertEqual(self.files[BASE + 'user'], (0o600, b'admin\n'))
        mode, password = self.files[BASE + 'kcpassword']
        self.assertEqual((mode, len(password)), (0o600, 12))
        for script in ('install.sh', 'capture-graphics.sh'):
            self.assertEqual(self.files[BASE + script][0], 0o700)

    def job(self, label):
        mode, body = self.files[f'Library/LaunchDaemons/{label}.plist']
        self.assertEqual(mode, 0o644)
        job = plistlib.loads(body)
        self.assertEqual(job['Label'], label)
        self.assertTrue(job['RunAtLoad'])
        return job

    def test_launch_daemons(self):
        login = self.job('org.unixnu.autologin')
        self.assertEqual(login['ProgramArguments'], ['/bin/sh', '/' + BASE + 'install.sh'])
        self.assertTrue(self.job('org.unixnu.graphics-log')['Disabled'])
        awake = self.job('org.unixnu.desktop-awake')
        self.assertTrue(awake['KeepAlive'])
        self.assertEqual(awake['ProgramArguments'], ['/usr/bin/caffeinate', '-d', '-i', '-s'])


if __name__ == '__main__':
    unittest.main()
