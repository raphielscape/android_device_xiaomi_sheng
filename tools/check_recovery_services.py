#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Check that SELinux lets the services of the recovery image start and do their work.

AOSP enforces SELinux in recovery, and nothing in the build compares the services with the policy.

1. Each service with a seclabel: the program exists, init may enter the domain, and the program is an
   entry point of it. In the ramdisk, a service without a seclabel cannot leave the domain of init.
2. Each shell script of a service: the domain has each access in the table ACCESS. The labels come from
   the policy and the contexts files of the image, so a changed label fails too. The rules count, also
   for a permissive domain.

Usage: check_recovery_services.py RAMDISK RECOVERY_SEPOLICY_CIL HOST_BIN
"""
import collections
import concurrent.futures
import pathlib
import re
import subprocess
import sys
import tempfile

SOC = "/sys/devices/platform/soc"
ADSP = f"{SOC}/3000000.remoteproc-adsp/remoteproc/remoteproc0"
UDC = f"{SOC}/a600000.ssusb/a600000.dwc3/udc/a600000.dwc3/state"
READ, WRITE = ("file", "open read"), ("file", "open write")
LOG = [("/dev", "dir", "search write add_name")]
# What the scripts in rootdir/recovery and their tools do. Keep each list equal to its script.
ACCESS = {
    "sheng-recovery-usb-readiness": LOG + [
        ("/proc/uptime", *READ),
        ("/sys/class/qcom-battery/sheng_usb_cc_owner_ready", *READ),
        ("/sys/class/qcom-battery/sheng_usb_cc_fresh_orientation", *READ),
        ("prop:ro.boot.usb.dwc3_msm", *READ),
        (f"{SOC}/a600000.ssusb/mode", *WRITE),
        (UDC, *READ),
        ("prop:vendor.sheng.recovery.usb_role_ready", "property_service", "set"),
        ("type:property_socket", "sock_file", "write")],
    "sheng-recovery-usb-bind": LOG + [
        ("prop:ro.product.device", *READ),
        ("prop:vendor.sheng.recovery.usb_role_ready", *READ),
        ("prop:sys.usb.configfs", *READ),
        ("prop:sys.usb.controller", *READ),
        ("prop:sys.usb.config", *READ),
        (UDC, *READ),
        ("/config/usb_gadget/g1", "dir", "search"),
        ("/config/usb_gadget/g1/configs/b.1/f1", "lnk_file", "read"),
        ("/config/usb_gadget/g1/UDC", "file", "open read write")],
    "sheng-recovery-hardware": LOG + [
        ("/sys/module/firmware_class/parameters/path", *READ),
        ("type:firmware_file", "dir", "search"),
        ("type:firmware_file", *READ),
        ("/sys/class/remoteproc", "dir", "open read search"),
        (f"{ADSP}/name", *READ),
        (f"{ADSP}/state", "file", "open read write")],
    "sheng-recovery-late-modules": LOG + [
        ("/proc/modules", *READ),
        ("/proc/cmdline", *READ),
        ("/proc/uptime", *READ),
        ("/dev/block/by-name/oops", "blk_file", "getattr"),
        ("type:self", "capability", "sys_module"),
        ("type:rootfs", "system", "module_load")],
    "sheng-recovery-touch": [
        ("type:tmpfs", "dir", "search write add_name"),
        ("/dev/xiaomi-touch", "chr_file", "open read write ioctl"),
        ("/dev/input", "dir", "open read search"),
        ("/dev/input/event0", "chr_file", "open read write"),
        ("/sys/devices/virtual/touch/touch_dev/touch_finger_status", "file", "open read write"),
        ("/proc/tp_fw_version", *WRITE),
        ("type:self", "capability", "sys_nice")],
}
# AOSP declares it in each recovery. init starts it only in the charger mode of a device without a recovery partition.
OPTIONAL_PROGRAMS = {"/system/bin/charger"}

Service = collections.namedtuple("Service", "name command seclabel file")


def read_services(ramdisk):
    services = []
    for path in sorted(ramdisk.rglob("*.rc")):
        current = None
        for line in path.read_text(errors="replace").splitlines():
            words = line.split("#", 1)[0].split()
            if not words:
                continue
            if words[0] in ("service", "on", "import"):
                current = None
                if words[0] == "service" and len(words) > 2:
                    current = len(services)
                    services.append(Service(words[1], words[2:], None, path.name))
            elif current is not None and words[0] == "seclabel" and len(words) == 2:
                services[current] = services[current]._replace(seclabel=words[1])
    return services


def resolve(ramdisk, name):
    """Follow the links of the image inside of the ramdisk. Return None if the file is missing."""
    path = pathlib.PurePosixPath(name)
    for _ in range(10):
        full = ramdisk / str(path).lstrip("/")
        if not full.is_symlink():
            return str(path) if full.is_file() else None
        path = path.parent / full.readlink()
    return None


class Labels:
    def __init__(self, ramdisk, cil):
        self.genfs = collections.defaultdict(list)
        for fs, path, label in re.findall(r'^\(genfscon (\S+) "?([^" ]+)"? (?:\w+ )?\(u object_r (\S+) ', cil, re.M):
            self.genfs[fs].append((path, label))
        self.files = self.contexts(ramdisk, "*file_contexts")
        self.props = self.contexts(ramdisk, "*property_contexts")

    @staticmethod
    def contexts(ramdisk, pattern):
        found = []
        for path in sorted(ramdisk.glob(pattern)):
            for line in path.read_text(errors="replace").splitlines():
                words = line.split("#", 1)[0].split()
                label = next((w for w in words[1:] if w.startswith("u:object_r:")), None)
                if label:
                    found.append((words[0], label.split(":")[2], words[-1] if len(words) > 2 else "", "exact" in words))
        return found

    def from_genfs(self, fs, path):
        matches = [(len(p), label) for p, label in self.genfs[fs] if path.startswith(p)]
        if not matches:
            raise ValueError(f"no genfs label for {fs} {path}")
        return max(matches)[1]

    def from_files(self, path):
        """Return the label of the longest fixed start, as libselinux prefers it."""
        found = []
        for pattern, label, *_ in self.files:
            try:
                if re.fullmatch(pattern, path):
                    found.append((len(re.match(r"[^.^$?*+|\[({\\]*", pattern)[0]), label))
            except re.error:
                continue
        return max(found)[1] if found else None

    def of(self, target):
        """Return each label that the target can have. ueventd changes labels in /sys after its first scan."""
        kind, _, name = target.partition(":")
        if kind == "type":
            return {name}
        if kind == "prop":
            exact = [label for prop, label, _, is_exact in self.props if is_exact and prop == name]
            if exact:
                return {exact[-1]}
            return {max((len(prop), label) for prop, label, _, is_exact in self.props
                        if not is_exact and name.startswith(prop))[1]}
        for start, fs in (("/sys", "sysfs"), ("/proc", "proc"), ("/config", "configfs")):
            if target.startswith(start + "/"):
                labels = {self.from_genfs(fs, target.removeprefix(start) if fs != "configfs" else "/")}
                later = self.from_files(target) if fs == "sysfs" else None
                return labels | ({later} if later and later != "sysfs" else set())
        label = self.from_files(target)
        if not label:
            raise ValueError(f"no label for {target}")
        return {label}


class Policy:
    def __init__(self, analyze, policy):
        self.analyze, self.policy = analyze, policy

    def allows(self, source, target, class_, permission):
        """Ask with a neverallow rule: it fails if the policy allows the access."""
        rule = f"neverallow {source} {source if target == 'self' else target}:{class_} {permission};"
        done = subprocess.run([self.analyze, self.policy, "neverallow", "-n", rule], capture_output=True, text=True)
        output = done.stdout + done.stderr
        if done.returncode and "violated by allow" in output:
            return True
        if done.returncode == 0 and not output.strip():
            return False
        raise ValueError(output.strip().splitlines()[0] if output.strip() else f"exit status {done.returncode}")


def check(ramdisk, labels, policy):
    problems, questions = [], []

    def ask(who, source, target, class_, permissions, text):
        questions.extend((who, source, target, class_, p, text) for p in permissions.split())

    services = read_services(ramdisk)
    if not services:
        return 0, 0, ["no services found"]
    for service in services:
        who = f"{service.name} ({service.file})"
        program = resolve(ramdisk, service.command[0])
        if not program:
            if service.command[0] not in OPTIONAL_PROGRAMS:
                problems.append(f"{who}: {service.command[0]} is not in the image")
            continue
        if not service.seclabel:
            problems.append(f"{who}: no seclabel")
            continue
        domain = service.seclabel.split(":")[2]
        # The ramdisk has no labels. init restores only its own.
        label = "init_exec" if program == "/system/bin/init" else "rootfs"
        ask(who, "init", domain, "process", "transition", "init may not enter the domain")
        ask(who, domain, label, "file", "entrypoint", f"{program} is not an entry point")
        if pathlib.PurePosixPath(program).name != "sh":
            continue
        script = service.command[1] if len(service.command) > 1 else ""
        name = pathlib.PurePosixPath(script).name
        if not resolve(ramdisk, script):
            problems.append(f"{who}: the script {script or '(none)'} is not in the image")
        if name not in ACCESS:
            problems.append(f"{who}: the script has no list in ACCESS")
            continue
        ask(who, domain, "rootfs", "file", "open read execute execute_no_trans", "the tools of the script")
        for target, class_, permissions in ACCESS[name]:
            try:
                for label in sorted(labels.of(target)):
                    ask(who, domain, label, class_, permissions, target)
            except ValueError as error:
                problems.append(f"{who}: {error}")

    def answer(question):
        who, source, target, class_, permission, text = question
        try:
            if policy.allows(source, target, class_, permission):
                return None
            return f"{who}: {source} {target}:{class_} {permission} is not allowed: {text}"
        except ValueError as error:
            return f"{who}: {source} {target}:{class_} {permission}: {error}"
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        problems += [p for p in pool.map(answer, questions) if p]
    return len(services), len(questions), problems


def same_policy(cil, policy, host):
    """The labels come from the CIL file, so the policy of the image must be made from it."""
    with tempfile.TemporaryDirectory() as folder:
        out = pathlib.Path(folder, "sepolicy")
        subprocess.run([host / "secilc", "-m", "-M", "true", "-G", "-O", "-c", "30", cil, "-o", out, "-f", "/dev/null"],
                       check=True, capture_output=True)
        return out.read_bytes() == policy.read_bytes()


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    ramdisk, cil, host = (pathlib.Path(a).resolve() for a in sys.argv[1:])
    if not same_policy(cil, ramdisk / "sepolicy", host):
        sys.exit(f"{cil} is not the source of the policy in the image")
    count, questions, problems = check(ramdisk, Labels(ramdisk, cil.read_text()),
                                       Policy(host / "sepolicy-analyze", ramdisk / "sepolicy"))
    for problem in problems:
        print(problem)
    if problems:
        sys.exit(1)
    print(f"{count} services in recovery, {questions} accesses allowed")


if __name__ == "__main__":
    main()
