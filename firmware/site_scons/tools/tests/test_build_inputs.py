#!/usr/bin/env python3
"""Dependency export tests: synthetic source trees, not downloaded dependencies."""
import hashlib
import struct
import json
from pathlib import Path
import sys
import subprocess
import tempfile
import unittest
from unittest.mock import patch, call
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import export_build_inputs as exporter
import weave_deps as deps
sys.path.insert(0, str(Path(__file__).resolve().parents[4]))
import fbt as arm
sys.path.insert(0,str(Path(__file__).resolve().parents[2]))
from weave_mpu_profile import production_defines, firmware_defines, shell_safe_defines


class BuildInputsTest(unittest.TestCase):
    def test_cpu1_flash_budget_and_compact_library_flags(self):
        from types import SimpleNamespace
        from unittest.mock import MagicMock
        from flipper.assets.coprobin import cpu1_flash_end
        fw = arm.ROOT
        radio = fw / arm.COPRO_STACK_BIN_DIR / arm.COPRO_STACK_BIN
        self.assertEqual(cpu1_flash_end(radio), 0x080D7000)
        self.assertEqual(cpu1_flash_end(radio, "0x080D5000"), 0x080D5000)
        for address in ("0x08000000", "0x080D6001", "0x080E0000"):
            with self.assertRaises(ValueError):
                cpu1_flash_end(radio, address)
        self.assertEqual(0x080D7000 - 0x08000000, 880640)
        self.assertEqual(0x080D7000 - 0x0800B000, 835584)
        namespace = {}
        exec((fw / "site_scons/tools/fbt_tools/fbt_hwtarget.py").read_text(), namespace)
        for base, compact, debug in ((True, True, False), (True, True, True), (False, True, False), (True, False, False)):
            env = MagicMock()
            env.__getitem__.side_effect = {"IS_BASE_FIRMWARE": base, "COMPACT": compact,
                                           "DEBUG": debug, "FW_LIB_OPTS": {"Default": {}}}.__getitem__
            env.get.return_value = "ble_profile"
            namespace["ApplyLibFlags"](env)
            calls = [c.kwargs for c in env.AppendUnique.call_args_list]
            self.assertEqual({"CPPDEFINES": ["WEAVE_COMPACT_LOGS"]} in calls, base and compact and not debug)
            self.assertEqual({"CCFLAGS": ["-flto", "-ffat-lto-objects"]} in calls, base and compact)

    def test_single_cli_and_native_dispatch(self):
        from types import SimpleNamespace
        project = Path(__file__).resolve().parents[4]
        self.assertEqual(arm.PROJECT, project)
        self.assertFalse((project / "firmware/fbt.py").exists())
        self.assertFalse((project / "firmware/site_scons/tools/validate_arm_build.py").exists())
        with tempfile.TemporaryDirectory() as folder:
            help_text = subprocess.check_output([sys.executable, str(project / "fbt.py"), "--help"], cwd=folder, text=True)
            for command in ("build", "sdk", "clean", "doctor", "flash", "backup", "restore", "region", "desktop", "validate"):
                self.assertIn(command, help_text)
            plan = subprocess.check_output([sys.executable, str(project / "fbt.py"), "validate", "--plan"], cwd=folder, text=True)
            for profile in arm.PROFILES:
                self.assertIn(f"[{profile}]", plan)
        with patch.object(arm, "clean", return_value=0) as clean:
            self.assertEqual(arm.main(["clean"]), 0)
            clean.assert_called_once_with()
        with patch.object(arm, "repair", return_value=0) as repair:
            self.assertEqual(arm.main(["doctor", "--diagnose"]), 0)
            repair.assert_called_once_with(["--diagnose"])
        with patch.object(arm, "flash", return_value=0) as flash:
            self.assertEqual(arm.main(["flash", "-p", "auto"]), 0)
            flash.assert_called_once_with(["-p", "auto"])
        with patch.object(arm, "_run_command", return_value=SimpleNamespace(returncode=0)), \
             patch.object(arm, "sync", return_value=0), patch.object(arm, "dependencies", return_value=0), \
             patch.object(arm, "compile_firmware", return_value=0) as compile_fw, \
             tempfile.TemporaryDirectory() as folder, patch.object(arm, "BUILD", Path(folder) / "build"):
            self.assertEqual(arm.main(["COMPACT=1", "firmware_all"]), 0)
            compile_fw.assert_called_once_with(["COMPACT=1", "firmware_all"])

    def test_root_options_without_shadowing_sdk_package(self):
        from types import SimpleNamespace
        from runpy import run_path
        project = arm.PROJECT
        options = run_path(str(project / "fbt.py"))
        self.assertEqual(options["DIST_SUFFIX"], (project / "VERSION").read_text().strip())
        self.assertEqual(options["ROOT"], project / "firmware")
        self.assertEqual(options["TARGET_HW"], 7)
        commandline = project / "firmware/site_scons/commandline.scons"
        # Execute actual SCons configuration loading fragment with a minimal Dir fixture.
        source = commandline.read_text().split("from pathlib import Path\nfrom runpy import run_path\n", 1)[1]
        vars = SimpleNamespace(options=[SimpleNamespace(key="DIST_SUFFIX", default="local"),
                                         SimpleNamespace(key="COMPACT", default=False),
                                         SimpleNamespace(key="UNKNOWN", default="unchanged")])
        exec("from pathlib import Path\nfrom runpy import run_path\n" + source, {
            "Dir": lambda _: SimpleNamespace(abspath=str(project / "firmware")),
            "vars": vars, "Return": lambda *_: None})
        self.assertEqual([option.default for option in vars.options], [options["DIST_SUFFIX"], 1, "unchanged"])
        # SDK/uFBT package remains independent of the root command file.
        actual_package = subprocess.check_output([sys.executable, "-c", "import fbt; print(fbt.__file__)"],
                                                  cwd=project / "firmware/site_scons/tools", text=True).strip()
        self.assertEqual(Path(actual_package), project / "firmware/site_scons/tools/fbt/__init__.py")

    def test_validation_profiles_are_separate_and_preserve_release(self):
        with tempfile.TemporaryDirectory() as folder:
            project = Path(folder)
            native = project / "firmware/build"
            release = project / "build"
            release.mkdir()
            published = release / "Weave-1.0.4-firmware.tgz"
            published.write_bytes(b"existing-release")
            def build(profile):
                self.assertFalse(native.exists())
                native.mkdir(parents=True)
                (native / "firmware.bin").write_text(profile)
            with patch.object(arm, "BUILD", native), patch.object(arm, "PUBLIC_BUILD", release), \
                 patch.object(arm, "validate_profile", side_effect=build) as compile_profile:
                self.assertEqual(arm.main(["validate"]), 0)
                self.assertEqual(compile_profile.call_args_list, [call(p) for p in arm.PROFILES])
                self.assertFalse(native.exists())
                for profile in arm.PROFILES:
                    self.assertEqual((release / "arm-validation" / profile / "firmware.bin").read_text(), profile)
                self.assertEqual(arm.main(["validate", "--profile", "mpu"]), 1)
                self.assertEqual(compile_profile.call_count, 3)
            self.assertEqual(published.read_bytes(), b"existing-release")

    def test_validation_failure_preserves_diagnostics_and_stops(self):
        with tempfile.TemporaryDirectory() as folder:
            project = Path(folder)
            native = project / "firmware/build"
            release = project / "build"
            def build(profile):
                native.mkdir(parents=True)
                (native / "log").write_text(profile)
                if profile == "mpu":
                    raise subprocess.CalledProcessError(2, ["fbt"])
            with patch.object(arm, "BUILD", native), patch.object(arm, "PUBLIC_BUILD", release), \
                 patch.object(arm, "validate_profile", side_effect=build) as compile_profile:
                self.assertEqual(arm.main(["validate"]), 1)
                self.assertEqual(compile_profile.call_args_list, [call("standard"), call("mpu")])
                self.assertEqual((release / "arm-validation/standard/log").read_text(), "standard")
                self.assertEqual((native / "log").read_text(), "mpu")
                self.assertEqual(arm.main(["validate", "--profile", "mpu"]), 1)
                self.assertEqual(compile_profile.call_count, 2)

    def test_arm_validation_profiles(self):
        for profile in arm.PROFILES:
            args = arm.build_arguments(profile)
            self.assertEqual(args[:2], ["COMPACT=1", "DEBUG=0"])
            self.assertEqual(args[-2:], ["firmware_all", "updater_all"])
            defines = [arg.split("=", 1)[1] for arg in args[2:-2]]
            base = firmware_defines(defines, defines, True)
            updater = firmware_defines(defines, defines, False)
            if profile == "standard":
                self.assertEqual(base, [])
            else:
                self.assertIn("WEAVE_RESTRICTED_FAP", base)
                self.assertFalse(any(d.startswith("WEAVE_MPU_") for d in updater))
            if profile == "secure-boot":
                for d in defines:
                    if d.startswith("WEAVE_BOOT_"):
                        self.assertIn(d, updater)
                self.assertEqual(len(bytes.fromhex(arm.TEST_ROOT)), 32)
                self.assertEqual(len(bytes.fromhex(arm.TEST_SCOPE)), 32)
        with self.assertRaises(ValueError):
            arm.build_arguments("unknown")

    def test_otp_updater_source_routing(self):
        # Execute the actual module script with a mocked SCons environment.
        # Check all profile/target pairs and the explicit source/object nodes.
        from unittest.mock import MagicMock
        fw = Path(__file__).resolve().parents[3]
        module = fw / "lib/update_util/SConscript"
        for profile in arm.PROFILES:
            defines = [a.split("=", 1)[1] for a in arm.build_arguments(profile)[2:-2]]
            for base in (True, False):
                env = MagicMock()
                libenv = env.Clone.return_value
                build = MagicMock()
                effective = firmware_defines(shell_safe_defines(defines), defines, base)
                env.__getitem__.side_effect = {"IS_BASE_FIRMWARE": base}.__getitem__
                env.get.return_value = effective
                libenv.__getitem__.side_effect = {"BUILD_DIR": build}.__getitem__
                libenv.GlobRecursive.return_value = ["module-source"]
                source_node = libenv.File.return_value
                object_node = build.Dir.return_value.File.return_value
                libenv.StaticObject.return_value = ["otp-object"]
                exec(compile(module.read_text(), str(module), "exec"), {
                    "Import": lambda *_: None, "Dir": lambda name: name,
                    "Return": lambda *_: None, "env": env,
                })
                if profile == "secure-boot" and not base:
                    build.Dir.assert_called_once_with("update_util")
                    build.Dir.return_value.File.assert_called_once_with("weave_otp_anchor.o")
                    libenv.File.assert_called_once_with("#/applications/services/weave/weave_otp_anchor.c")
                    libenv.StaticObject.assert_called_once_with(target=object_node, source=source_node)
                    self.assertTrue((fw / "applications/services/weave/weave_otp_anchor.c").is_file())
                    libenv.StaticLibrary.assert_called_once_with("${FW_LIB_NAME}", ["module-source", "otp-object"])
                else:
                    libenv.StaticObject.assert_not_called()
                    libenv.StaticLibrary.assert_called_once_with("${FW_LIB_NAME}", ["module-source"])

    def test_otp_shell_safe_defines(self):
        args = arm.build_arguments("secure-boot")
        defines = [arg.split("=", 1)[1] for arg in args[2:-2]]
        safe = shell_safe_defines(defines)
        self.assertEqual(len(safe), len(defines) + 14)
        self.assertTrue(all("{" not in d and "}" not in d and "," not in d for d in safe))
        for base in (True, False):
            effective = firmware_defines(safe, defines, base)
            self.assertTrue(all(d in effective for d in safe if "_WORD" in d))
        source = Path(__file__).resolve().parents[3] / "applications/services/weave"
        # Exercise a real shell with brace expansion enabled, not just argv.
        # Both macro forms must produce exactly the same 32 bytes.
        with tempfile.TemporaryDirectory() as folder:
            folder = Path(folder)
            unit = folder / "otp.c"
            exe = folder / "otp"
            unit.write_text('#include "weave_otp_anchor.h"\n#include <stdio.h>\n'
                            'static const uint8_t root[] = WEAVE_BOOT_OTP_ROOT_KEY;\n'
                            'static const uint8_t scope[] = WEAVE_BOOT_OTP_SCOPE;\n'
                            '_Static_assert(sizeof(root)==32 && sizeof(scope)==32, "size");\n'
                            'int main(void) { fwrite(root,1,32,stdout); fwrite(scope,1,32,stdout); return 0; }\n')
            import shlex
            command = "gcc -std=gnu2x -Wall -Wextra -Werror -I " + shlex.quote(str(source)) + " "
            command += " ".join("-D"+d for d in safe) + " " + shlex.quote(str(unit)) + " -o " + shlex.quote(str(exe))
            subprocess.run(["bash", "-c", command], check=True)
            self.assertEqual(subprocess.check_output([str(exe)]), bytes.fromhex(arm.TEST_ROOT+arm.TEST_SCOPE))
            legacy = [d for d in defines if d.startswith(("WEAVE_BOOT_OTP_ROOT_KEY=", "WEAVE_BOOT_OTP_SCOPE="))]
            subprocess.run(["gcc", "-std=gnu2x", "-Wall", "-Wextra", "-Werror", "-I", str(source),
                            *["-D"+d for d in legacy], str(unit), "-o", str(exe)], check=True)
            self.assertEqual(subprocess.check_output([str(exe)]), bytes.fromhex(arm.TEST_ROOT+arm.TEST_SCOPE))
        root = "WEAVE_BOOT_OTP_ROOT_KEY=" + arm.initializer(arm.TEST_ROOT)
        for invalid in ([root, root], ["WEAVE_BOOT_OTP_ROOT_KEY={0}"],
                        [root.replace("0xd7", "0x100")], ["WEAVE_BOOT_OTP_ROOT_KEY_WORD0=1"]):
            with self.assertRaises(ValueError):
                shell_safe_defines(invalid)

    def test_arm_validation_stops_on_failed_build(self):
        with tempfile.TemporaryDirectory() as folder:
            with patch.object(arm, "ROOT", Path(folder)), patch.object(arm.subprocess, "run", side_effect=subprocess.CalledProcessError(1, ["fbt"])) as build, patch.object(arm, "verify_image") as verify:
                with self.assertRaises(subprocess.CalledProcessError):
                    arm.validate_profile("secure-boot")
                build.assert_called_once()
                verify.assert_not_called()

    def test_arm_image_validation(self):
        # Minimal ELF32 fixture; checks the validation logic, not actual linking.
        with tempfile.TemporaryDirectory() as folder:
            elf = Path(folder) / "firmware.elf"
            binary = Path(folder) / "firmware.bin"
            base = 0x0800B000
            vector = struct.pack("<II", 0x20030000, base + 9) + b"\x00" * 8
            names = b"\x00.isr_vector\x00.shstrtab\x00"
            shoff = 52 + len(vector) + len(names)
            header = b"\x7fELF\x01\x01\x01" + bytes(9) + struct.pack(
                "<HHIIIIIHHHHHH", 2, 40, 1, base + 9, 0, shoff, 0, 52, 0, 0, 40, 3, 2)
            raw = header + vector + names + bytes(40) + struct.pack(
                "<10I", 1, 1, 2, base, 52, len(vector), 0, 0, 4, 0) + struct.pack(
                "<10I", 13, 3, 0, 0, 52 + len(vector), len(names), 0, 0, 1, 0)
            elf.write_bytes(raw)
            binary.write_bytes(vector)
            arm.verify_image(elf, binary, ".isr_vector", base, base + 4096)
            for wrong_base, limit in ((base - 4096, base + 4096), (base, base + 8)):
                with self.assertRaises(ValueError):
                    arm.verify_image(elf, binary, ".isr_vector", wrong_base, limit)
            binary.write_bytes(bytes(len(vector)))
            with self.assertRaises(ValueError):
                arm.verify_image(elf, binary, ".isr_vector", base, base + 4096)
            binary.write_bytes(vector)
            elf.write_bytes(raw[:20])
            with self.assertRaises(ValueError):
                arm.verify_image(elf, binary, ".isr_vector", base, base + 4096)

    def test_mpu_production_profile(self):
        root="WEAVE_NATIVE_FAP_ROOT_HEX="+"ab"*32
        mode="WEAVE_MPU_PRODUCTION"
        flags=["WEAVE_EXPERIMENTAL_MPU_TASKS","WEAVE_NATIVE_FAP_AUTH","WEAVE_RESTRICTED_FAP"]
        self.assertEqual(production_defines([mode,root],True),flags)
        self.assertEqual(production_defines([mode,root],False),[])
        self.assertEqual(production_defines([],True),[])
        self.assertEqual(production_defines([mode,root,*flags],True),[])
        for definitions in ([mode],[mode,root,root],[mode,"WEAVE_NATIVE_FAP_ROOT_HEX="+"00"*32],
                            [mode,"WEAVE_NATIVE_FAP_ROOT_HEX=bad"],[mode,root,flags[0]+"=0"],
                            [mode+"=0",root]):
            with self.assertRaises(ValueError): production_defines(definitions,True)

    def test_mpu_effective_defines(self):
        mode="WEAVE_MPU_PRODUCTION"
        root="WEAVE_NATIVE_FAP_ROOT_HEX="+"ab"*32
        flags=["WEAVE_EXPERIMENTAL_MPU_TASKS", "WEAVE_NATIVE_FAP_AUTH", "WEAVE_RESTRICTED_FAP"]
        ordinary=["_GNU_SOURCE", "OTHER=5", ("FAP_VERSION", "1")]
        for supplied in ([mode,root], [mode+"=1",root,*flags], [mode,root,flags[0]+"=1"]):
            inherited=ordinary+supplied
            base=firmware_defines(inherited,supplied,True)
            self.assertEqual(base[:len(ordinary)],ordinary)
            self.assertEqual({x.split("=",1)[0] for x in base[len(ordinary):]},
                             {mode,root.split("=",1)[0],*flags})
            self.assertEqual(len(base),len(ordinary)+5)
            self.assertEqual(firmware_defines(inherited,supplied,False),ordinary)
        self.assertEqual(firmware_defines(ordinary,[],True),ordinary)
        self.assertEqual(firmware_defines(ordinary+flags[:1],flags[:1],False),ordinary)
        for supplied in ([mode], [mode,root,flags[0]+"=0"], [flags[2],root], [flags[1]],
                         [flags[0]+"=0"], [flags[0],flags[0]]):
            for base in (True,False):
                with self.assertRaises(ValueError): firmware_defines(ordinary+supplied,supplied,base)

    def test_mpu_compile_time_profile(self):
        config=Path(__file__).resolve().parents[3]/"targets/f7/inc"
        mode="WEAVE_MPU_PRODUCTION"
        root="WEAVE_NATIVE_FAP_ROOT_HEX="+"ab"*32
        flags=["WEAVE_EXPERIMENTAL_MPU_TASKS", "WEAVE_NATIVE_FAP_AUTH", "WEAVE_RESTRICTED_FAP"]
        with tempfile.TemporaryDirectory() as folder:
            mock=Path(folder)
            (mock/"core").mkdir()
            for name in ("stm32wbxx.h", "stm32wb55_linker.h", "core/check.h"):
                (mock/name).touch()
            def preprocess(defines):
                return subprocess.run(["gcc","-E","-x","c","-I",str(mock),"-I",str(config),
                    *["-D"+flag for flag in defines],"-"], input='#include <FreeRTOSConfig.h>\n',
                    text=True,capture_output=True)
            for defines in ([], ["FURI_RAM_EXEC"], [mode,root,*flags], [flags[0]]):
                result=preprocess(defines)
                self.assertEqual(result.returncode,0,result.stderr)
            for defines in ([mode], [mode,root,*flags[:2]], [mode,root,*flags[:2],flags[2]+"=0"],
                            [mode+"=0",root,*flags], ["FURI_RAM_EXEC",mode,root,*flags],
                            ["FURI_RAM_EXEC",flags[0]]):
                result=preprocess(defines)
                self.assertNotEqual(result.returncode,0,defines)

    def test_fetch_only_requested_submodule(self):
        upstream = Path('/upstream')
        with patch.object(deps, 'retry_git') as run:
            with self.assertRaisesRegex(RuntimeError, 'pinned release'):
                deps.fetch_dependency(upstream, Path('lib/FreeRTOS-Kernel'))
            deps.fetch_dependency(upstream, Path('lib/mbedtls'))
        self.assertEqual(run.call_args_list, [
            call(['submodule', 'update', '--init', '--recursive', '--jobs', '2', '--', 'lib/mbedtls'],
                 cwd=upstream, label='submodule lib/mbedtls'),
        ])

    def test_freertos_version_and_cache(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            kernel = root / 'lib/FreeRTOS-Kernel'
            for name in ('include/task.h', 'tasks.c', 'queue.c', 'portable/GCC/ARM_CM4F/port.c',
                         'portable/GCC/ARM_CM4_MPU/port.c', 'portable/Common/mpu_wrappers_v2.c'):
                target = kernel / name
                target.parent.mkdir(parents=True, exist_ok=True)
                target.touch()
            header = kernel / 'include/task.h'
            header.write_text('#define tskKERNEL_VERSION_NUMBER "V10.5.1"\n')
            self.assertFalse(deps.ready(kernel))
            header.write_text('#define tskKERNEL_VERSION_NUMBER "V10.6.2"\n')
            self.assertTrue(deps.ready(kernel))
            (kernel / 'portable/Common/mpu_wrappers_v2.c').unlink()
            self.assertFalse(deps.ready(kernel))
            with patch.object(deps, 'ROOT', root), patch.object(deps, 'FREERTOS', kernel),                  patch.object(deps, 'CACHE', root / 'cache'):
                self.assertEqual(deps.cache_path(kernel), root / 'cache/releases/FreeRTOS-Kernel-V10.6.2')
                # Old cache links are recognized but obsolete sources are never reused.
                legacy = deps.CACHE / 'lib/FreeRTOS-Kernel'
                legacy.parent.mkdir(parents=True)
                kernel.rename(legacy)
                kernel.symlink_to(legacy, target_is_directory=True)
                self.assertTrue(deps.previous_cache_link(kernel))
                deps.relocate_cache_link(kernel)
                self.assertFalse(kernel.is_symlink())
                self.assertTrue(legacy.is_dir())


    def test_retry_git(self):
        failure = subprocess.CalledProcessError(128, ['git'])
        with patch.object(deps, 'run', side_effect=[failure, None]) as run, \
             patch.object(deps.time, 'sleep') as sleep:
            deps.retry_git(['submodule', 'update'], label='fixture')
            self.assertEqual(run.call_count, 2)
            self.assertEqual(run.call_args.args[0][-2:], ['submodule', 'update'])
            sleep.assert_called_once_with(2)
        with patch.object(deps, 'run', side_effect=failure) as run, \
             patch.object(deps.time, 'sleep'):
            with self.assertRaisesRegex(RuntimeError, 'fixture: git exit 128 after 3 attempts'):
                deps.retry_git(['clone'], label='fixture')
            self.assertEqual(run.call_count, 3)

    def test_export(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            firmware = root / 'firmware'
            dep = firmware / 'lib' / 'test'
            cache = root / 'cache'
            cache.mkdir()
            dep.parent.mkdir(parents=True)
            dep.symlink_to(cache, target_is_directory=True)
            (root / 'VERSION').write_text('1.0.4\n')
            (cache / 'source.c').write_bytes(b'test source')
            (cache / '.git').write_text('not exported')
            out = root / 'inputs.zip'
            with patch.object(exporter.weave_deps, 'ROOT', firmware):
                exporter.export(out, [dep])
                with zipfile.ZipFile(out) as archive:
                    name = 'firmware/lib/test/source.c'
                    self.assertEqual(set(archive.namelist()), {name, 'weave-inputs-manifest.json'})
                    manifest = json.loads(archive.read('weave-inputs-manifest.json'))
                    self.assertEqual(manifest['files_sha256'][name], hashlib.sha256(b'test source').hexdigest())
                with self.assertRaises(RuntimeError):
                    exporter.export(out, [dep])
                with self.assertRaises(RuntimeError):
                    exporter.export(root / 'missing.zip', [firmware / 'missing'])
                with self.assertRaises(RuntimeError):
                    exporter.export(cache / 'nested.zip', [dep])
                (cache / 'outside').symlink_to(root / 'VERSION')
                with self.assertRaises(RuntimeError):
                    exporter.export(root / 'unsafe.zip', [dep])
                self.assertFalse((root / 'unsafe.zip').exists())


if __name__ == '__main__':
    unittest.main(verbosity=2)
