"""Run the production AvailabilityVersions bootstrap stage in isolated trees."""
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import textwrap
import unittest

REPO_ROOT = Path(__file__).resolve().parents[2]
BUILD_SCRIPT = REPO_ROOT / 'scripts' / 'build-xnu-4k-baseline.sh'
POST_STAGE_SENTINEL = 73

UPSTREAM_SYMLINK_RULE = (
    '  install(CODE "execute_process(COMMAND ${CMAKE_COMMAND} -E create_symlink '
    '${filepath} ${sympath})")'
)
SAFE_SYMLINK_RULE = (
    '  install(CODE "file(CREATE_LINK [[${filepath}]] [[${sympath}]] SYMBOLIC)")'
)
EXPECTED_SYMLINKS = {
    'System/Library/Frameworks/Kernel.framework/Versions/A/PrivateHeaders/AvailabilityInternalPrivate.h':
        '../../../../../../../usr/local/include/AvailabilityInternalPrivate.h',
    'System/Library/Frameworks/Kernel.framework/Versions/A/PrivateHeaders/AvailabilityProhibitedInternal.h':
        '../../../../../../../usr/local/include/AvailabilityProhibitedInternal.h',
    'System/Library/Frameworks/Kernel.framework/Versions/A/Headers/os/availability.h':
        '../../../../../../../../usr/include/os/availability.h',
    'System/Library/Frameworks/Kernel.framework/Versions/A/Headers/Availability.h':
        '../../../../../../../usr/include/Availability.h',
    'System/Library/Frameworks/Kernel.framework/Versions/A/Headers/AvailabilityInternal.h':
        '../../../../../../../usr/include/AvailabilityInternal.h',
    'System/Library/Frameworks/Kernel.framework/Versions/A/Headers/AvailabilityInternalLegacy.h':
        '../../../../../../../usr/include/AvailabilityInternalLegacy.h',
    'System/Library/Frameworks/Kernel.framework/Versions/A/Headers/AvailabilityMacros.h':
        '../../../../../../../usr/include/AvailabilityMacros.h',
    'System/Library/Frameworks/Kernel.framework/Versions/A/Headers/AvailabilityVersions.h':
        '../../../../../../../usr/include/AvailabilityVersions.h',
}

FAKE_MAKEFILE = textwrap.dedent('''\
    SRCROOT ?= $(CURDIR)

    install:
    \t$(CMAKE) -G Ninja -DCMAKE_MAKE_PROGRAM=$(NINJA) -DSRCROOT=$(SRCROOT) \\
    \t\t-DOBJROOT=$(OBJROOT) -DSYMROOT=$(SYMROOT) -DDSTROOT=$(DSTROOT) \\
    \t\t-DDRIVERKIT=0 -DSYSTEM_PREFIX= -DCONFIG_EXCLAVEKIT=0 \\
    \t\t-DCONFIG_EXCLAVECORE=0 -DINSTALL_KERNEL_HEADERS=1 \\
    \t\t-S $(SRCROOT) -B $(OBJROOT)
    \t$(NINJA) -C $(OBJROOT) install
''')

FAKE_CMAKE_LISTS = f'''cmake_minimum_required(VERSION 3.19.6)
project("AvailabilityVersions" NONE)

if(EXISTS "${{SRCROOT}}/fail-configure")
  message(FATAL_ERROR "synthetic AvailabilityVersions configure failure")
endif()
if(EXISTS "${{SRCROOT}}/fail-install")
  install(CODE "message(FATAL_ERROR \\"synthetic AvailabilityVersions install failure\\")")
endif()

file(MAKE_DIRECTORY "${{OBJROOT}}/os")
file(WRITE "${{OBJROOT}}/availability-arguments.txt"
  "SRCROOT=${{SRCROOT}}\\n"
  "OBJROOT=${{OBJROOT}}\\n"
  "SYMROOT=${{SYMROOT}}\\n"
  "DSTROOT=${{DSTROOT}}\\n"
  "DRIVERKIT=${{DRIVERKIT}}\\n"
  "SYSTEM_PREFIX=${{SYSTEM_PREFIX}}\\n"
  "CONFIG_EXCLAVEKIT=${{CONFIG_EXCLAVEKIT}}\\n"
  "CONFIG_EXCLAVECORE=${{CONFIG_EXCLAVECORE}}\\n"
  "INSTALL_KERNEL_HEADERS=${{INSTALL_KERNEL_HEADERS}}\\n"
  "CMAKE_MAKE_PROGRAM=${{CMAKE_MAKE_PROGRAM}}\\n")

set(USR_LOCAL_LIBEXEC "${{DSTROOT}}${{SYSTEM_PREFIX}}/usr/local/libexec")
set(USR_LOCAL_INCLUDE "${{DSTROOT}}${{SYSTEM_PREFIX}}/usr/local/include")
set(USR_INCLUDE "${{DSTROOT}}${{SYSTEM_PREFIX}}/usr/include")

macro(install_symlink filepath sympath)
  get_filename_component(parentpath ${{sympath}} DIRECTORY)
  make_directory(${{parentpath}})
{UPSTREAM_SYMLINK_RULE}
endmacro(install_symlink)

add_custom_command(
  OUTPUT "${{OBJROOT}}/availability"
  COMMAND "${{SRCROOT}}/availability" --preprocess "${{SRCROOT}}/availability" "${{OBJROOT}}/availability"
  DEPENDS "${{SRCROOT}}/availability" "${{SRCROOT}}/availability.dsl"
)
add_custom_target(phony_target ALL DEPENDS "${{OBJROOT}}/availability")
install(PROGRAMS "${{OBJROOT}}/availability" DESTINATION "${{USR_LOCAL_LIBEXEC}}" RENAME availability.pl)

set(LOCAL_HEADERS AvailabilityInternalPrivate.h AvailabilityProhibitedInternal.h)
set(PUBLIC_HEADERS Availability.h AvailabilityInternal.h AvailabilityInternalLegacy.h AvailabilityMacros.h AvailabilityVersions.h)
foreach(header ${{LOCAL_HEADERS}})
  file(WRITE "${{OBJROOT}}/${{header}}" "${{header}}\\n")
  install(FILES "${{OBJROOT}}/${{header}}" DESTINATION "${{USR_LOCAL_INCLUDE}}")
  install_symlink("../../../../../../../usr/local/include/${{header}}" "${{DSTROOT}}/System/Library/Frameworks/Kernel.framework/Versions/A/PrivateHeaders/${{header}}")
endforeach()

if(EXISTS "${{SRCROOT}}/interrupt-install")
  install(CODE "message(FATAL_ERROR \\"synthetic interruption after private headers\\")")
endif()

file(WRITE "${{OBJROOT}}/os_availability.h" "os_availability.h\\n")
install(FILES "${{OBJROOT}}/os_availability.h" DESTINATION "${{USR_INCLUDE}}/os" RENAME availability.h)
install_symlink("../../../../../../../../usr/include/os/availability.h" "${{DSTROOT}}/System/Library/Frameworks/Kernel.framework/Versions/A/Headers/os/availability.h")

foreach(header ${{PUBLIC_HEADERS}})
  file(WRITE "${{OBJROOT}}/${{header}}" "${{header}}\\n")
  install(FILES "${{OBJROOT}}/${{header}}" DESTINATION "${{USR_INCLUDE}}")
  install_symlink("../../../../../../../usr/include/${{header}}" "${{DSTROOT}}/System/Library/Frameworks/Kernel.framework/Versions/A/Headers/${{header}}")
endforeach()
'''

FAKE_AVAILABILITY = '''#!/bin/sh
set -eu
[ "$1" = "--preprocess" ]
mkdir -p "$(dirname "$3")"
cp "$2" "$3"
chmod 755 "$3"
'''


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


class AvailabilityVersionsStageTests(unittest.TestCase):
    def setUp(self):
        self.cmake = shutil.which('cmake')
        self.ninja = shutil.which('ninja')
        if not (self.cmake and self.ninja):
            self.fail('cmake and ninja are required to exercise the build stage')

    def prepare_tree(self, *, spaced=False, with_source=True, workspace=None):
        prefix = 'availability versions ' if spaced else 'availability-versions-'
        # The ordinary-path case must not inherit spaces from the host TMPDIR.
        base = Path(tempfile.gettempdir()).resolve()
        if not spaced and any(c.isspace() for c in str(base)):
            base = Path('/tmp').resolve()
        temporary = tempfile.TemporaryDirectory(prefix=prefix, dir=base)
        self.addCleanup(temporary.cleanup)
        root = Path(temporary.name).resolve()
        if workspace:
            root = root / workspace
            root.mkdir()

        scripts = root / 'scripts'
        scripts.mkdir()
        shutil.copyfile(BUILD_SCRIPT, scripts / 'build-xnu-4k-baseline.sh')
        (scripts / 'prepare-xnu-source.py').write_text(
            'from pathlib import Path\n'
            'Path("post-availability-stage-reached").write_text("ok\\n")\n'
            f'raise SystemExit({POST_STAGE_SENTINEL})\n'
        )

        xnu = root / 'refer' / 'xnu'
        xnu.mkdir(parents=True)
        (xnu / '.git').mkdir()
        (root / '.cache' / 'xnu-work' / '.git').mkdir(parents=True)

        tools = root / ('tool chain' if spaced else 'tools')
        tools.mkdir()
        for name, target in [('cmake', self.cmake), ('ninja', self.ninja)]:
            (tools / name).symlink_to(target)
        git_wrapper = tools / 'git'
        git_wrapper.write_text(
            '#!/bin/sh\n'
            'if [ "$1" = "-C" ] && [ "$2" = "refer/xnu" ] && '
            '[ "$3" = "rev-parse" ] && [ "$4" = "HEAD" ]; then\n'
            '  printf "%s\\n" "$UNIXNU_XNU_COMMIT"\n'
            '  exit 0\n'
            'fi\n'
            'echo "unexpected network-capable git invocation: $*" >&2\n'
            'exit 97\n'
        )
        git_wrapper.chmod(0o755)

        source = root / 'refer' / 'AvailabilityVersions'
        source.mkdir(parents=True)
        (source / '.git').mkdir()
        if with_source:
            (source / 'Makefile').write_text(FAKE_MAKEFILE)
            (source / 'CMakeLists.txt').write_text(FAKE_CMAKE_LISTS)
            availability = source / 'availability'
            availability.write_text(FAKE_AVAILABILITY)
            availability.chmod(0o755)
            (source / 'availability.dsl').write_text('fixture\n')

        return root, tools, source

    def run_stage(self, root, tools):
        env = os.environ.copy()
        env.pop('DESTDIR', None)
        env['PATH'] = f"{tools}:{env.get('PATH', '')}"
        env['UNIXNU_PATCH_LIST'] = 'offline-test'
        env['UNIXNU_XNU_COMMIT'] = 'fixture-xnu-revision'
        env['GIT_ALLOW_PROTOCOL'] = 'file'
        return subprocess.run(
            ['bash', str(root / 'scripts' / 'build-xnu-4k-baseline.sh')],
            cwd=root,
            env=env,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )

    def assert_stage_succeeded(self, result, root):
        self.assertEqual(
            result.returncode,
            POST_STAGE_SENTINEL,
            f'stage did not reach the post-AvailabilityVersions sentinel:\n{result.stdout}',
        )
        self.assertTrue((root / 'post-availability-stage-reached').is_file())

    def assert_installed_outputs(self, root, tools):
        installed = root / '.cache' / 'fakeroot'
        availability = installed / 'usr' / 'local' / 'libexec' / 'availability.pl'
        self.assertTrue(availability.is_file())
        self.assertTrue(os.access(availability, os.X_OK))

        for relative, target in EXPECTED_SYMLINKS.items():
            link = installed / relative
            with self.subTest(link=relative):
                self.assertTrue(link.is_symlink(), f'missing symlink: {link}')
                self.assertEqual(os.readlink(link), target)
                self.assertTrue(link.is_file(), f'broken symlink: {link}')

        arguments = (root / 'build' / 'availability' / 'availability-arguments.txt').read_text()
        expected = {
            'SRCROOT': str(root / 'refer' / 'AvailabilityVersions'),
            'OBJROOT': str(root / 'build' / 'availability'),
            'SYMROOT': str(root / 'build' / 'availability'),
            'DSTROOT': str(installed),
            'DRIVERKIT': '0',
            'SYSTEM_PREFIX': '',
            'CONFIG_EXCLAVEKIT': '0',
            'CONFIG_EXCLAVECORE': '0',
            'INSTALL_KERNEL_HEADERS': '1',
            'CMAKE_MAKE_PROGRAM': str(tools / 'ninja'),
        }
        self.assertEqual(dict(line.split('=', 1) for line in arguments.splitlines()), expected)

    def test_ordinary_path_still_installs(self):
        root, tools, source = self.prepare_tree(spaced=False)
        original = digest(source / 'CMakeLists.txt')

        result = self.run_stage(root, tools)

        self.assert_stage_succeeded(result, root)
        self.assert_installed_outputs(root, tools)
        self.assertEqual(digest(source / 'CMakeLists.txt'), original)
        self.assertFalse((root / 'build' / 'availability-spaced-project').exists())

    def test_spaced_workspace_and_tools_install_all_symlinks(self):
        root, tools, source = self.prepare_tree(spaced=True)
        original = digest(source / 'CMakeLists.txt')
        stale_cache = root / 'build' / 'availability' / 'CMakeCache.txt'
        stale_cache.parent.mkdir(parents=True)
        stale_cache.write_text('CMAKE_HOME_DIRECTORY:INTERNAL=/stale/source\n')

        result = self.run_stage(root, tools)

        self.assert_stage_succeeded(result, root)
        self.assert_installed_outputs(root, tools)
        self.assertEqual(digest(source / 'CMakeLists.txt'), original)

        generated = root / 'build' / 'availability-spaced-project'
        self.assertEqual([path.name for path in generated.iterdir()], ['CMakeLists.txt'])
        generated_lists = (generated / 'CMakeLists.txt').read_text()
        self.assertNotIn(UPSTREAM_SYMLINK_RULE, generated_lists)
        self.assertEqual(generated_lists.count(SAFE_SYMLINK_RULE), 1)

        spaced_cache = (
            root / 'build' / 'availability-spaced-build' / 'CMakeCache.txt'
        ).read_text()
        self.assertIn(
            f'CMAKE_HOME_DIRECTORY:INTERNAL={generated}',
            spaced_cache,
        )
        self.assertEqual(
            stale_cache.read_text(),
            'CMAKE_HOME_DIRECTORY:INTERNAL=/stale/source\n',
        )

    def test_spaced_workspace_with_closing_brackets_installs_all_symlinks(self):
        root, tools, source = self.prepare_tree(spaced=True, workspace='Build [XNU [4K]]')
        original = digest(source / 'CMakeLists.txt')

        result = self.run_stage(root, tools)

        self.assert_stage_succeeded(result, root)
        self.assert_installed_outputs(root, tools)
        self.assertEqual(digest(source / 'CMakeLists.txt'), original)

    def test_warm_install_cache_skips_configure_and_install(self):
        root, tools, source = self.prepare_tree(spaced=True, with_source=False)
        installed = root / '.cache' / 'fakeroot'
        availability = installed / 'usr/local/libexec/availability.pl'
        availability.parent.mkdir(parents=True)
        availability.write_text('cached availability tool\n')
        availability.chmod(0o755)
        for relative, target in EXPECTED_SYMLINKS.items():
            link = installed / relative
            link.parent.mkdir(parents=True, exist_ok=True)
            header = (link.parent / target).resolve()
            header.parent.mkdir(parents=True, exist_ok=True)
            header.write_text('cached header\n')
            link.symlink_to(target)

        result = self.run_stage(root, tools)

        self.assert_stage_succeeded(result, root)
        self.assertEqual(availability.read_text(), 'cached availability tool\n')
        self.assertFalse((root / 'build' / 'availability').exists())

    def test_interrupted_install_retries_and_preserves_unrelated_files(self):
        root, tools, source = self.prepare_tree(spaced=True)
        installed = root / '.cache' / 'fakeroot'
        unrelated = installed / 'usr/include/unrelated.h'
        unrelated.parent.mkdir(parents=True)
        unrelated.write_text('keep me\n')
        interrupt = source / 'interrupt-install'
        interrupt.touch()

        failed = self.run_stage(root, tools)

        self.assertNotIn(failed.returncode, (0, POST_STAGE_SENTINEL))
        self.assertIn('synthetic interruption after private headers', failed.stdout)
        self.assertFalse((root / 'post-availability-stage-reached').exists())
        self.assertTrue(os.access(installed / 'usr/local/libexec/availability.pl', os.X_OK))
        for relative in EXPECTED_SYMLINKS:
            self.assertEqual((installed / relative).is_symlink(), '/PrivateHeaders/' in relative)

        interrupt.unlink()
        self.assert_stage_succeeded(self.run_stage(root, tools), root)
        self.assert_installed_outputs(root, tools)
        self.assertEqual(unrelated.read_text(), 'keep me\n')

    def test_damaged_cache_repairs_headers_and_symlinks(self):
        root, tools, _ = self.prepare_tree()
        self.assert_stage_succeeded(self.run_stage(root, tools), root)
        installed = root / '.cache' / 'fakeroot'
        framework = installed / 'System/Library/Frameworks/Kernel.framework/Versions/A'
        for damage in ('missing header', 'missing link', 'wrong link'):
            with self.subTest(damage=damage):
                if damage == 'missing header':
                    (installed / 'usr/local/include/AvailabilityInternalPrivate.h').unlink()
                elif damage == 'missing link':
                    (framework / 'Headers/os/availability.h').unlink()
                else:
                    link = framework / 'Headers/AvailabilityVersions.h'
                    link.unlink()
                    link.symlink_to('Availability.h')
                    self.assertTrue(link.is_file())
                self.assert_stage_succeeded(self.run_stage(root, tools), root)
                self.assert_installed_outputs(root, tools)

    def test_configure_failure_is_fatal(self):
        root, tools, source = self.prepare_tree(spaced=True)
        (source / 'fail-configure').write_text('fail\n')

        result = self.run_stage(root, tools)

        self.assertNotIn(result.returncode, (0, POST_STAGE_SENTINEL))
        self.assertFalse((root / 'post-availability-stage-reached').exists())
        self.assertIn('synthetic AvailabilityVersions configure failure', result.stdout)
        self.assertFalse(
            (root / '.cache' / 'fakeroot' / 'usr' / 'local' / 'libexec' / 'availability.pl').exists()
        )

    def test_install_failure_is_fatal(self):
        root, tools, source = self.prepare_tree(spaced=True)
        (source / 'fail-install').write_text('fail\n')

        result = self.run_stage(root, tools)

        self.assertNotIn(result.returncode, (0, POST_STAGE_SENTINEL))
        self.assertFalse((root / 'post-availability-stage-reached').exists())
        self.assertIn('synthetic AvailabilityVersions install failure', result.stdout)
        self.assertFalse(
            (root / '.cache' / 'fakeroot' / 'usr' / 'local' / 'libexec' / 'availability.pl').exists()
        )

    def test_spaced_transform_rejects_changed_source(self):
        for label, replacement in [
            ('missing', '  message(STATUS "unexpected upstream source")\n'),
            ('duplicate', f'{UPSTREAM_SYMLINK_RULE}\n{UPSTREAM_SYMLINK_RULE}\n'),
        ]:
            with self.subTest(label=label):
                root, tools, source = self.prepare_tree(spaced=True)
                cmake_lists = source / 'CMakeLists.txt'
                text = cmake_lists.read_text()
                self.assertEqual(text.count(UPSTREAM_SYMLINK_RULE), 1)
                cmake_lists.write_text(text.replace(UPSTREAM_SYMLINK_RULE, replacement))
                original = digest(cmake_lists)

                result = self.run_stage(root, tools)

                self.assertNotIn(result.returncode, (0, POST_STAGE_SENTINEL))
                self.assertFalse((root / 'post-availability-stage-reached').exists())
                self.assertIn('expected exactly one AvailabilityVersions symlink rule', result.stdout)
                self.assertEqual(digest(cmake_lists), original)


if __name__ == '__main__':
    unittest.main()
