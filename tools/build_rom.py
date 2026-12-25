"""Build Accu64 with the pinned native MIPS GCC toolchain and Reality Development Kit (RDK)."""

import argparse
import fcntl
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shlex
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory


ROOT = Path(__file__).resolve().parent.parent
LOCKFILE = ROOT / "tools/rom-toolchain.json"
LOCK = json.loads(LOCKFILE.read_text())
SYSTEM, MACHINE = platform.system(), platform.machine()
HOST = f"{SYSTEM.lower()}-{MACHINE}"
MAKE = "gmake" if SYSTEM == "Darwin" else "make"


def run(*args, **kwargs):
    return subprocess.run(args, check=True, **kwargs)


def output(*args, **kwargs):
    return subprocess.check_output(args, text=True, **kwargs).strip()


def sha256(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def download(url, digest, destination, *options):
    if not destination.is_file() or sha256(destination) != digest:
        partial = destination.with_suffix(destination.suffix + ".part")
        run("curl", "--fail", "--location", "--retry", "3", *options, "--output", partial, url)
        if sha256(partial) != digest:
            partial.unlink()
            raise ValueError(f"SHA-256 mismatch for {url}")
        partial.replace(destination)
    return destination


def linux_package(architecture, downloads, destination):
    asset, digest = LOCK["linux_packages"][architecture]
    release_arch = {"x86_64": "amd64", "aarch64": "arm64"}[architecture]
    # These immutable compiler packages predate the SDK move to RDK.
    release_url = ("https://github.com/DragonMinded/libdragon/releases/download/"
                   f"toolchain-continuous-prerelease/gcc-toolchain-mips64-{release_arch}.deb")
    filename = downloads / f"gcc-{asset}.deb"
    # Use GitHub's public download route first. Hosted runners can exhaust
    # the anonymous API quota, and both routes must match the same digest.
    try:
        package = download(release_url, digest, filename)
    except (subprocess.CalledProcessError, ValueError):
        asset_url = f"https://api.github.com/repos/DragonMinded/libdragon/releases/assets/{asset}?download=1"
        package = download(asset_url, digest, filename, "--header", "Accept: application/octet-stream")
    destination.mkdir()
    if SYSTEM == "Linux":
        run("dpkg-deb", "--extract", package, destination)
    else:
        run("/usr/bin/tar", "-xf", package, "-C", destination, "data.tar.gz")
        run("/usr/bin/tar", "-xzf", destination / "data.tar.gz", "-C", destination)
    return destination / "opt/libdragon"


def mac_toolchain(downloads, staging, env, jobs):
    for url, digest in LOCK["sources"]:
        download(url, digest, downloads / url.rsplit("/", 1)[1])
    url, digest = LOCK["recipe"]
    recipe = download(url, digest, downloads / f"build-toolchain-{digest[:12]}.sh")
    script = staging / "build-toolchain.sh"
    # Use the developer's Homebrew dependencies and a user-writable prefix.
    # Keep the upstream recipe's diagnostics on the caller's stdout/stderr.
    contents = re.sub(r"^[ \t]*brew install -q .*\n|^exec > >\(tee .*\n", "",
                      recipe.read_text(), flags=re.MULTILINE)
    contents = re.sub(r"^([ \t]*make install[\w-]*) \|\| .*$", r"\1",
                      contents, flags=re.MULTILINE)
    # The native executables are complete here. The shared MIPS runtime
    # comes from the package, so skip rebuilding Newlib and libstdc++.
    contents, replacements = re.subn(r"^make install-gcc$", "make install-gcc\nexit 0",
                                    contents, count=1, flags=re.MULTILINE)
    if replacements != 1:
        raise ValueError("The pinned macOS recipe has no install-gcc step.")
    script.write_text(contents)

    prefix = staging / "native"
    make_bin = Path(output("brew", "--prefix", "make")) / "libexec/gnubin"
    texinfo_bin = Path(output("brew", "--prefix", "texinfo")) / "bin"
    run("bash", script, cwd=staging, env={
        **env,
        "PATH": f"{make_bin}:{texinfo_bin}:{env['PATH']}",
        "N64_INST": str(prefix),
        "BUILD_PATH": str(staging / "build"),
        "DOWNLOAD_PATH": str(downloads),
        "JOBS": str(jobs),
    })
    return prefix


def copy_target_runtime(canonical, native):
    # Every host links the same target archives in the same member order.
    # Keep the native driver, backends, binutils and compiler plugins.
    for path in ("mips64-elf/include", "mips64-elf/lib"):
        if (native / path).is_dir():
            shutil.rmtree(native / path)
        shutil.copytree(canonical / path, native / path, symlinks=True)
    gcc_lib = Path("lib/gcc/mips64-elf") / LOCK["gcc"]
    for source in (canonical / gcc_lib).rglob("*"):
        if source.suffix in {".a", ".o"}:
            destination = native / source.relative_to(canonical)
            destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, destination)


def check_compiler(prefix, env):
    gcc = prefix / "bin/mips64-elf-gcc"
    if output(gcc, "-dumpfullversion", env=env) != LOCK["gcc"]:
        raise ValueError(f"Unexpected GCC version in {prefix}")
    assembler = prefix / "bin/mips64-elf-as"
    version = output(assembler, "--version", env=env).splitlines()[0].split()[-1]
    if version != LOCK["binutils"]:
        raise ValueError(f"Unexpected binutils version in {prefix}")


def install_toolchain(cache, prefix, env, jobs):
    if prefix.is_dir():
        return

    downloads = cache / "downloads"
    downloads.mkdir(exist_ok=True)
    prefix.parent.mkdir(exist_ok=True)
    with TemporaryDirectory(prefix="toolchain-", dir=cache) as temporary:
        staging = Path(temporary)
        canonical = linux_package("x86_64", downloads, staging / "canonical")
        if SYSTEM == "Darwin":
            native = mac_toolchain(downloads, staging, env, jobs)
        elif MACHINE == "aarch64":
            native = linux_package(MACHINE, downloads, staging / "native")
        else:
            native = canonical
        if native != canonical:
            copy_target_runtime(canonical, native)
        check_compiler(native, env)
        native.rename(prefix)


def sdk_revision(env):
    entry = output("git", "ls-files", "--stage", "--", "rdk", cwd=ROOT, env=env).split()
    if len(entry) != 4 or entry[0] != "160000" or entry[2] != "0":
        raise ValueError("The Git index must contain one RDK submodule revision.")
    sdk = ROOT / "rdk"
    if not (sdk / ".git").exists() or output("git", "-C", sdk, "rev-parse", "HEAD", env=env) != entry[1]:
        raise ValueError("Run git submodule update --init --checkout rdk before building.")
    return entry[1]


def install_sdk(cache, prefix, compiler, revision, env, jobs):
    if prefix.is_dir():
        return

    prefix.parent.mkdir(exist_ok=True)
    build_dir = ROOT / "build"
    build_dir.mkdir(exist_ok=True)
    # The SDK Makefile uses the physical source directory in unquoted
    # include flags. Keep sources out of the cache, which may be a symlink.
    with (TemporaryDirectory(prefix="rdk-source-", dir=build_dir) as source_dir,
          TemporaryDirectory(prefix="rdk-install-", dir=cache) as install_dir):
        source = Path(source_dir)
        staging = Path(install_dir)
        archive = staging / "sdk.tar"
        run("git", "-C", ROOT / "rdk", "archive", f"--output={archive}", revision, env=env)
        run("tar", "-xf", archive, "-C", source)

        sdk = staging / "sdk"
        sdk_env = {**env, "N64_INST": str(sdk), "N64_GCCPREFIX": str(compiler)}
        # RDK includes the Newlib headers in its ROM backtraces. Normalize
        # their source paths even when the compiler is reached through a symlink.
        cache_paths = sorted({compiler, compiler.resolve()}, key=lambda path: -len(str(path)))
        sdk_flags = shlex.join(f"-fdebug-prefix-map={path}=/n64-toolchain" for path in cache_paths)
        run(MAKE, f"-j{jobs}", "install", cwd=source,
            env={**sdk_env, "CFLAGS": sdk_flags, "CXXFLAGS": sdk_flags})
        tools = ("n64tool", "n64sym", "n64elfcompress", "ed64romconfig", "mkdfs")
        run(MAKE, f"-j{jobs}", *(f"{tool}-install" for tool in tools),
            cwd=source / "tools", env=sdk_env)
        sdk.rename(prefix)


def build(args):
    if not (SYSTEM == "Darwin" or SYSTEM == "Linux" and MACHINE in LOCK["linux_packages"]):
        raise ValueError(f"No pinned native ROM toolchain for {HOST}")
    if not shutil.which(MAKE):
        raise ValueError(f"Install GNU Make 4.3 or later ({MAKE}).")
    # Start with the host tools and a consistent locale. Compiler overrides,
    # search paths and Make flags from the caller do not enter the ROM build.
    env = {key: os.environ[key] for key in ("PATH", "HOME", "TMPDIR") if key in os.environ}
    env.update(LC_ALL="C", TZ="UTC", SOURCE_DATE_EPOCH="1", PYTHONHASHSEED="0")
    revision = sdk_revision(env)
    parallel = re.search(r"(?:^| )-j(\d+)(?: |$)", os.environ.get("MAKEFLAGS", ""))
    jobs = int(parallel[1]) if parallel else os.cpu_count() or 1
    cache = Path(os.environ.get("ACCU64_CACHE_DIR", Path.home() / ".cache/accu64")).expanduser().absolute()
    if any(character.isspace() for character in str(cache)):
        raise ValueError("The RDK build requires an ACCU64_CACHE_DIR path without whitespace.")
    compiler = cache / "toolchains" / f"{HOST}-{sha256(LOCKFILE)[:16]}"
    sdk = cache / "sdk" / f"rdk-{compiler.name}-{revision}-{sha256(Path(__file__))[:12]}"
    if not compiler.is_dir() or not sdk.is_dir():
        cache.mkdir(parents=True, exist_ok=True)
        with (cache / "install.lock").open("a") as lock:
            fcntl.flock(lock, fcntl.LOCK_EX)
            install_toolchain(cache, compiler, env, jobs)
            install_sdk(cache, sdk, compiler, revision, env, jobs)
    check_compiler(compiler, env)

    if args.setup_only:
        return
    stamp = ROOT / "build/toolchain-config"
    stamp.parent.mkdir(exist_ok=True)
    with (stamp.parent / ".rom.lock").open("a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        config = f"{compiler}\n{sdk}\n"
        if not stamp.exists() or stamp.read_text() != config:
            stamp.write_text(config)
        run(MAKE, f"-j{jobs}", "-f", "tools/rom.mk", f"ACCU64_REQUIRED_RAM={args.ram}",
            f"ACCU64_HUE_PURPLE={args.hue}", f"ACCU64_SKIP_TESTS={args.skip_tests}",
            f"N64_ROM_ELFCOMPRESS={args.elf_compress}", cwd=ROOT,
            env={**env, "N64_INST": str(sdk), "N64_GCCPREFIX": str(compiler)})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ram", choices=("4", "8"), default="4")
    parser.add_argument("--hue", choices=("0", "1"), default="1")
    parser.add_argument("--skip-tests", default="")
    parser.add_argument("--elf-compress", choices=("0", "1", "2", "3"), default="1",
                        help="resident ELF compression level (0 disables compression)")
    parser.add_argument("--setup-only", action="store_true")
    try:
        build(parser.parse_args())
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print(f"Accu64 build failed: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
