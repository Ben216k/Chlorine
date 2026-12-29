# Chlorine - Switch 2 Crash Reporter

Chlorine is a kaiHEN-based replacement for `creport` to obtain the full crash report for games, homebrew apps, plugins, system applets, and system programs, unencrypted, and most importantly: with a trace. 

> [!CAUTION]
> 
> This program takes over a system module in its entirety and uses that to write to your error log. If your console goes online again, this leaves a noticeable trace that could easily ban your console from online. Do not use this unless you're developing homebrew or game mods and know what you're doing, and are willing to accept the risks. 
> 
> [Chlorinate](https://github.com/Ben216k/Chlorinate) blocks some of this risk by redirecting `erpt` to use your SD card.


## How does it work?

**This documentation also explains how kaiHEN's built in creport works. That is because it started here, and they are nearly the same program.** The Chlorine app is still used for getting crash reports out of the error log.

Chlorine mounts a new module above `creport`'s `main` module by patching in an `rtld`, and then intercepts the arguments the original `main` would use to generate an encrypted crash report and uses them to attach to the crashing program, read all the necessary details, save it, and cleanly close the program. This stops before `main`, so Nintendo's original `creport` is entirely replaced.

`creport` doesn't have the permissions to write to anything or call nearly any other service handles, so instead it passes the report on to `erpt` to add an error to the console's error history (hence the ban risk) with an attached txt file with the full crash report.

The Chlorine homebrew app then presents this error report for partial viewing on the console, but can place the full report onto your SD card at `sdmc:/chlorine/YYYY-MM-DD HH-MM-SS <Program Name>.txt` (and sometimes `.jpg`). Chlorine will show more than the error log in settings on the console, since occasionally the system asks for errors to be hidden.

This obviously doesn't catch crashes that aren't caught by `creport`, but most crashes while developing homebrew and mods should go in that direction (including some fatals), and this will save you an incredible amount of time. This should be able to catch everything under the sun that's not a KIP or higher, including games, homebrew apps, plugins, system applets, and system programs.

The Chlorine app can delete reports from the console, but this does not solve the ban risk (but maybe [Chlorinate](https://github.com/Ben216k/Chlorinate) does?). There can still be inconsistencies in your error log, and even cycling all 50 system stored errors doesn't mean any telemetry from using this program is gone. The act of deleting errors outside the natural cycle may also leave negative telemetry on your console. 

The app can also list and save errors that aren't crash reports. Do not share these, they can have your console's serial number and Wi-Fi name.

## Installation

Download `chlorine.nro` from the [latest release](https://github.com/Ben216k/Chlorine/releases/latest) and install to `sdmc:/switch/chlorine.nro`.

Should there be extra features we can add to the `creport` replacement, I will demo it on this repository with an `rtld` file you can install to `sdmc:/kaihen/contents/0400000000000036/exefs/rtld`. These changes, if useful and functional, will be proposed as a PR to upstream kaiHEN.

**Chlorine requires kaiHEN v1.0.0 or later.**

If you used a version of Chlorine before kaiHEN v1.0.0, you want to delete `sdmc:/kaihen/contents/0400000000000036/exefs/rtld` if you still have it.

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

- kurumuz, Souldbminer, and its contributors for kaiHEN
- Chlorine was developed with assistance from Anthropic's Claude Opus 5.5/5.6 during research, implementation, and debugging. Design/architectural/user-facing decisions and this document were entirely made by me.

![Chlorine Homebrew app preview](extras/chlorine-app.jpg)