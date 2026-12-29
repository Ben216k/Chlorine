# Chlorine - Switch 2 Crash Reporter

Chlorine is a kaiHEN-based replacement for `creport` to obtain the full crash report for games, homebrew apps, plugins, system applets, and system programs, unencrypted, and most importantly: with a trace. 

> [!CAUTION]
> 
> This program takes over a system module in its entirety and uses that to write to your error log. If your console goes online again, this leaves a noticeable trace that could easily ban your console from online. Do not use this unless you're developing homebrew or game mods and know what you're doing, and are willing to accept the risks. 
> 
> [Chlorinate](https://github.com/Ben216k/Chlorinate) blocks some of this risk by redirecting `erpt` to use your SD card.


## How does it work?

Chlorine mounts a new module above `creport`'s `main` module by patching in an `rtld`, and then intercepts the arguments the original `main` would use to generate an encrypted crash report and uses them to attach to the crashing program, read all the necessary details, save it, and cleanly close the program. This stops before `main`, so Nintendo's original `creport` is entirely replaced.

`creport` doesn't have the permissions to write to anything or call nearly any other service handles, so instead it passes the report on to `erpt` to add an error to the console's error history (hence the ban risk) with an attached txt file with the full crash report.

The Chlorine homebrew app then presents this error report for partial viewing on the console, but can place the full report onto your SD card at `sdmc:/chlorine/YYYY-MM-DD HH-MM-SS <Program Name>.txt` (and sometimes `.jpg`). Chlorine will show more than the error log in settings on the console, since occasionally the system asks for errors to be hidden.

Upstream kaiHEN blocks LayeredFS to programs that are not games, Chlorine, unfortunately, depends on a modified version of kaiHEN that skips that check. I have a fork with files available to download based on the `94ad64a` commit, which allows codefs modding to system programs and includes this `creport` replacement as a bundled feature of kaiHEN. See the installation instructions below for how to install this.

This obviously doesn't catch crashes that aren't caught by `creport`, but most crashes while developing homebrew and mods should go in that direction (including some fatals), and this will save you an incredible amount of time. This should be able to catch everything under the sun that's not a KIP or higher, including games, homebrew apps, system applets, and system programs (plugins and HEN/RO if my fork of kaiHEN is installed or ouncebrew/kaihen#89 is merged).

The Chlorine app can delete reports from the console, but this does not solve the ban risk (but maybe [Chlorinate](https://github.com/Ben216k/Chlorinate) does?). There can still be inconsistencies in your error log, and even cycling all 50 system stored errors doesn't mean any telemetry from using this program is gone. The act of deleting errors outside the natural cycle may also leave negative telemetry on your console. 

The app can also list and save errors that aren't crash reports. Do not share these, they can have your console's serial number and Wi-Fi name.

I was asked to open a PR to upstream this functionality into kaiHEN, so I did (ouncebrew/kaihen#77) and am waiting on feedback or it merging. This would remove the requirement to install the `rtld` file, as kaiHEN would bundle the `creport` replacement and install it itself automatically. The mod path will override kaiHEN's bundled version. As of v1.3.0, my PR's version of creport and Chlorine's are functionally the same.

## Installation

Until a new version of kaiHEN releases with my changes, or at the very least system codefs modding, you will need a fork of kaiHEN to run Chlorine. I do provide a pre-compiled version, which is ouncebrew/kaihen@94ad64a plus some PRs I think are likely to merge **including my bundled creport**. This means that, should you use my release, you do NOT need to add `sdmc:/kaihen/contents/0400000000000036/exefs/rtld`, though `chlorine-creport` v1.3.0 is the same as the `creport` in my PR. 

If you'd like to install that version of kaiHEN, consider where you are coming from:

#### A version of kaiHEN without hot reloading (like the last release, kaiHEN 20261201.1):

1. Download [this release from my fork of kaiHEN](https://github.com/Ben216k/kaihen/releases/tag/20261227.chlorine)
2. Power off your console and take the SD card out.
3. If your entrypoint tool uses a computer and requires being passed a kaiHEN folder, point it to your downloaded and extracted copy of the kaiHEN folder. If it runs entirely on device, copy the contents of `sdcard/` in that release zip to your SD card.
4. Download the latest Chlorine release zip, and copy `chlorine.nro` to `sdmc:/switch/chlorine.nro`. 
5. Insert the SD card into your console, turn it back on, and use your entrypoint tool.
6. Good job. You will no longer have to reboot to restart HEN unless you crash your console. Should you crash your console, there's a decent chance Chlorine will have an error report for you. [Chlorinate](https://github.com/Ben216k/Chlorinate) reduces the risk of you losing Chlorine's error report to the 17 million errors created by the system in its vain attempts to connect to the internet.

#### Any version of kaiHEN with hot reloading:

1. Download [this release from my fork of kaiHEN](https://github.com/Ben216k/kaihen/releases/tag/20261227.chlorine)
2. Use your preferred homebrew tool (FTP, MTP, etc) to copy the contents of `sdcard/` to your SD card.
3. Download the latest Chlorine release zip, and copy `chlorine.nro` to `sdmc:/switch/chlorine.nro`. 
4. Run your favorite HEN hot reloading app.
5. Good job. 

If you're on a fork of kaiHEN that already has system codefs modding (like okaihen), you do not need to install my version of kaiHEN. You do need to copy `sdmc:/kaihen/contents/0400000000000036/exefs/rtld` from the release zip, in addition to the Chlorine app. I will assume you know who you are.

#### If you are confused

You should wait. This tool is focused on developers, especially until there is a release of kaiHEN that supports it more directly. 

**Building from source:** have devkitPro with [ounce-devkit](https://github.com/ouncebrew/ounce-devkit) and `switch-zlib`, then run `make`. Output will be in `./build/sd`.


## Every detail featured in the log

- Chlorine's version
- The original arguments passed to `creport` by the system (containing the crashed game's PID)
- Chlorine's attempt to attach (`attach 00000000` is a success) and the debug events provided by the kernel.
    - `type 0` details about the process
    - `type 4` the faulting thread and its named exception
    - `type 4` the event caused by the debugger attaching
- The modules of the program with build IDs, names, and their offset ranges (when available)
- The error code, the exception's details, dying message when available
- Tons of details about the faulting thread:
    - The kernel ID, thread name, and the thread's registers
    - The frame pointer `fp`, the stack pointer `sp`, `psr` condition flags
    - The faulting instruction `pc`, the return address `lr` from the most recent `bl`
    - The backtrace from `fp` (up to 48 frames)
    - Demangled function names where available
    - The raw instructions at and around `pc` and `lr`
    - The stack 0x400 bytes upward from `sp`
    - The data memory at the registers from 0x20 before to 0x60 after
    - The thread's IPC buffer
- Brief details about other threads (name, `pc`, `lr`, a backtrace, the `svc` if they're waiting on the kernel)
- A memory map with address, size, type, attributes, and permissions for each region.
- The debugger, program, and Chlorine closing
- A screenshot if the console asks for one

An example report can be found [here](extras/unallowedcall-example.txt).

If this is not everything you need, please tell me in an issue and I'll look to implement it! 

## License

Chlorine is licensed under GNU General Public License, version 2 only (GPL-2.0-only, [LICENSE](LICENSE)), with the exemption below.

Exemptions:
- [Nintendo](https://github.com/Nintendo) is exempt from GPLv2 licensing and may (at its option) instead license any source code authored for Chlorine under the Zero-Clause BSD license.


## Credits

- kurumuz and Souldbminer for kaiHEN
- Chlorine was developed with assistance from Anthropic's Claude Opus 5.5/5.6 during research, implementation, and debugging. Design/architectural/user-facing decisions and this document were entirely made by me.

![Chlorine Homebrew app preview](extras/chlorine-app.jpg)