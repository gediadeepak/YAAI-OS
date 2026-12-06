# Disk-loaded apps: first x86-64 ABI

Build from the repository's Code directory:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\user_apps\build_apps.ps1
```

LLVM assembles hello.S and crash.S as ELF objects and links standalone
build/apps/hello.elf, crash.elf and notes.elf with app.ld. These files are not linked
into BOOTX64.EFI. build.ps1 also builds them, and export_virtualbox.ps1
includes them under EFI/YAAI on the installer VDI.

In Terminal (F1):

```text
run hello
run crash
tasks
```

Hello writes a message and deliberately exits with code 7. Crash executes UD2;
its task faults with vector 6, releases its pages and leaves the desktop running.
A looping app remains READY and can be stopped with `kill ID`.

## Disk path

Firmware reads the three optional sample files from the current boot filesystem
before ExitBootServices. BootInfo records their loader-owned buffers, which the
physical allocator keeps reserved. The kernel seeds missing samples into YAAIFS and refreshes recognized shipped
versions using the ownership manifest described below. Modified app binaries
and ordinary documents are preserved.
The updater also copies the separate samples to the installed EFI volume.

`run hello` resolves hello.elf; `run folder/demo.elf` resolves that YAAIFS path.
Names are case-insensitive. The loader reads at most 16 KiB and validates the
complete supported program-header layout before allocating a task. Readable
files on YAAIFS always take precedence, even if their ELF contents are invalid.
The boot-media catalog is a fallback for missing samples or live sessions
without a documents volume. Other filenames require readable YAAIFS storage.

On a fresh installation the first kernel session seeds YAAIFS from the installer
files; future installed boots can read those files without the installer.
On an update, seed files arrive via the installed EFI volume. If copying a
sample fails, boot continues and reports that optional samples were unavailable.
Deleting a shipped sample can cause it to be seeded again when its EFI copy
is present. This is sample provisioning, not a package manager.
The ISO exporter currently includes only the kernel; use the VDI exporter for
the sample bundle, or provide ELF files through a YAAIFS volume.

## Supported ELF subset

The wire structures follow the [ELF header](https://gabi.xinuos.com/elf/02-eheader.html)
and [program header](https://gabi.xinuos.com/elf/07-pheader.html) layouts.
This is a restricted YAAI ABI, not support for Linux executables:

- ELF64, little endian, System V identification, version 1, ET_EXEC, machine 62.
- Header size 64, program header size 56, one to eight program headers.
- Exactly one PT_LOAD with flags 5 (read and execute), at 0x0000400000000000.
- Nonempty file-backed code, file size no greater than memory size, at most 4096
  bytes mapped; the entry point must lie inside the file-backed code.
- Segment alignment is 1 or 4096; offsets, sizes and table extents are bounded
  without unchecked integer addition.
- PT_NULL and non-executable PT_GNU_STACK (flags 6) may accompany the load.
  Other program types, dynamic linking, TLS, writable load segments and
  duplicate loads are rejected. Section headers are not used.
- A private 4096-byte writable, NX stack occupies base+12288 to base+16384.
  The intervening two pages are guards. No heap, argv or libc yet. File/message calls are described below.

The kernel copies code into a fresh page and releases the source buffer for
reuse; a running app never executes directly from the file-read buffer.
Each task retains its own page tables, registers and x87/SSE context. AVX
and FSGSBASE are disabled during execution. Firmware SYSCALL/SYSENTER entry
paths are disabled, then restored on return; only the int 0x80 gate is supported.
A return IP/stack outside the app's code/stack range is contained as a task fault.
These are development isolation checks, not a claim of a fully hardened sandbox.

## System calls

Use `int $0x80`, with the call number in RAX. This uses YAAI registers and
services, not the Linux syscall ABI.

| RAX | Arguments | Result |
| --- | --- | --- |
| 1 | RDI: pointer in this app's code or stack; RSI: byte count | RAX: bytes captured, or -1 for an invalid/full range |
| 2 | RDI: exit code | Stops the task and releases its physical pages |
| 3–10 | File, message and yield arguments (see below) | Per-call results |
| Other | None | RAX: -38 |

Pending output is limited to 255 bytes per task and is printed by Terminal after the
initial slices or by `tasks`. Control characters are sanitized except newline.
A launch gets up to four scheduler calls in the command handler, then any
remaining work continues in the background. Results remain available until
their slot is reused. There are four slots shared with taskstart demos.

## Debugging and checks

- APP NOT FOUND: no YAAIFS file or optional sample matches the normalized path.
- INVALID OR UNSUPPORTED ELF64 APP: inspect ELF headers with llvm-readelf;
  confirm app.ld, segment flags and entry point. No task pages are allocated.
- APPS: ELF loaded into private address space: validation and allocation passed.
- APP EXIT CODE: the app reached syscall 2; Hello's expected value is 7.
- APP FAULT CONTAINED / VECTOR: inspect the app instruction and saved vector.
- READY with increasing quanta: the timer is interrupting the app.
- ELF LOADER TESTS PASSED: the x86 boot suite verified bounds, invalid layouts,
  unsupported fast syscalls, bad return stacks, persistent file launch, exit,
  crash, copied-code ownership, preemption and memory reclamation.

tests/user_apps_smoke.py exercises the desktop through QMP. Prepare the exact
bundle under build/apps-verified/esp and a disposable copy of an installed disk
at build/apps-verified/test-system.img before running it. It updates that copy,
runs Hello/Crash, then boots the copy alone and repeats. It never uses the
user's attached system VDI. Logs are kept beside the test disk.

This milestone targets x86-64 PC UEFI with legacy PIC/PIT support. ARM64's
shared desktop still builds, but ARM user-app loading is not implemented.
Larger address spaces, data/heap mappings, a fuller SDK and additional app services
remain work needed before a browser-engine port.

## File and message ABI (x86-64)

The independent Notes sample is launched with `run notes`; it now uses its own
graphical window when the desktop host is available (see below). Its console
fallback remains a Terminal editor.
Type printable ASCII, Enter or Backspace to edit at the end of the document;
F6 saves user-note.txt, and Esc closes it. If edits are unsaved, the first Esc
asks for confirmation; a second Esc discards, while F6 saves. Its buffer is
1024 bytes. A larger existing file is refused and left intact. Save failures
leave edits in memory for retry. This app does not replace the built-in
graphical Notes app and does not yet provide selection, arbitrary cursor
movement or a file picker. F1 restores its Terminal view after switching apps.

The editor itself, including its buffer, editing, load/save decisions and
message loop, runs in notes.elf at CPL3. Terminal forwards input as messages
from sender 0 and displays drained stdout, interpreting form-feed as clear
only for this foreground app. A user process cannot forge sender 0 through
the send syscall. Other app messages are ignored by Notes. File operations
and the small endpoint-0 service execute in the kernel with interrupts off;
they are not independently scheduled service processes yet.

Additional int 0x80 calls:

| RAX | Input | Result |
| --- | --- | --- |
| 3: open | RDI: filename bytes; RSI: length; RDX: rights | RAX: private handle 1–4 |
| 4: read | RDI: handle; RSI: writable buffer; RDX: capacity 1–4096; R10: offset | RAX: bytes read; RDX: total file size on success |
| 5: replace | RDI: handle; RSI: source bytes; RDX: length 0–4096 | RAX: bytes saved; replaces the whole file |
| 6: close | RDI: handle | RAX: 0 |
| 7: send | RDI: destination task ID; RSI: bytes; RDX: length 1–64 | RAX: bytes queued |
| 8: receive | RDI: writable buffer; RSI: capacity 1–64 | RAX: bytes received; RDX: authenticated sender |
| 9: yield | None | RAX: 0 when this READY task is resumed |
| 10: task ID | None | RAX: this task's ID |

Rights are READ=1, WRITE=2 and CREATE=4. CREATE requires WRITE and only permits
a missing name; it does not truncate a file at open. Actual creation occurs
on replace. Names are 1–31 ASCII letters/digits/dot/dash/underscore, normalized
to lower case. Dot, dot-dot and directory paths are rejected in this first
file-service ABI. Handles are private to a task, capture its granted rights
and are cleared on exit/fault/stop. Read-only mounts are enforced by YAAIFS.
This is a single-user root-documents API, not per-user filesystem permissions.

The service checks that a handle's filename/slot still matches before use.
A pending create refuses to overwrite a file another writer created in the
meantime. Reads expose total size so an editor can reject oversized documents
rather than accidentally save a truncated prefix. Whole-file replace uses
YAAIFS's existing transactional write path. Kernel source buffers are checked
before I/O; receive/read may write only into the caller's private stack.
Code pages, kernel addresses, cross-page and overflowing ranges are rejected.

Each task has an eight-message FIFO of at most 64 bytes per message. No
allocation or blocking wait occurs in send/receive. An undersized receive
leaves its message queued. Destination 0 handles PING (reply PONG) and INFO
(reply YAAI services v1); replies come from sender 0. Other destinations must
be live READY task IDs. Messages to a stopped task are rejected, and old
queues are cleared before a slot is reused. The scheduler and services run
on one CPU; these queues do not yet implement multicore synchronization.

Negative results include -1 invalid user buffer, -2 missing file/task,
-5 storage failure, -7 insufficient receive buffer/unsupported file size,
-9 invalid/stale file handle, -11 empty/full queue, -13 denied/read-only,
-17 a pending filename was created elsewhere, -22 invalid argument,
-24 all four handles in use, -28 volume full and -38 unknown syscall.
No filesystem operations can be directed at arbitrary host files or disks
through these calls.

tests/user_services_test.c and user_service_probe.S cover file rights,
private handles/queues, FIFO limits and buffer validation through the real
user-mode syscall gate. user_notes_test.c runs the actual ELF editor, checks
typing/Backspace/save/reload, the two-Esc prompt, oversized input and a
read-only save failure. These checks run under the required ELF LOADER TESTS
PASSED marker at both x86 RAM sizes. user_notes_smoke.py adds the graphical
Terminal workflow on an isolated installed-disk copy, then boots it alone
to verify persistence and discard behavior. Prepare its bundle and disposable
disk under build/notes-verified before running it.

## Graphical app windows (x86-64)

On the desktop, `run notes` now opens a separate **YAAI Notes** window. Open
accepts an existing root filename, Save writes it, and the app presents its own
Save/Discard/Cancel prompt before closing or opening over unsaved edits.
The default document remains user-note.txt. Use Alt+Tab to restore a minimized
app. The existing built-in Notes editor remains available through its usual
desktop/file flows. If no graphical host is bound, notes.elf falls back to the
Terminal editor, including the serial-console and boot-test workflows.

This first GUI editor still edits at the end with printable ASCII, Enter and
Backspace, with a 1024-byte limit. It does not yet support arbitrary cursor
placement, selection or a directory browser. Open is an app-owned filename
dialog; it rejects missing, oversized or non-ASCII/LF documents while retaining
the current buffer and file handle. File read/write decisions remain in user
space; the host only paints the copied drawing frame and posts input messages.

Additional calls:

| RAX | Input | Result |
| --- | --- | --- |
| 11: create window | RDI: printable title; RSI: byte length 1–40 | RAX: window ID 8–11; -19 when no GUI host exists |
| 12: present frame | RDI: frame bytes; RSI: exactly 1424 | RAX: 0, -9 for no owned surface, -22 for invalid frame |

Each task may own one surface, with four surfaces total. IDs 8–11 are reserved
in the shared window manager; ownership is assigned from the active task, not
an app-supplied PID. A drawing frame is copied completely before use, so later
app writes cannot change a pending frame. Failed validation retains the last
valid frame. Title/frame pointers use the same range checks as the other calls.

The wire layout uses little-endian 32-bit fields:

```c
struct Draw {
    uint32_t type, id;
    int32_t x, y, width, height;
    uint32_t text_offset, text_length;
}; // 32 bytes
struct Frame {
    uint32_t version, count, reserved[2]; // version 1, reserved zero
    struct Draw commands[8];
    char text[1152];
}; // 1424 bytes
```

Types are 1=text, 2=button and 3=wrapped text area with an end caret. Drawing
coordinates are relative to the client area. Coordinates and extents are
bounded to 4096, strings must lie in the text array, and text accepts printable
ASCII/newline. Buttons require unique IDs 1–255. All rectangles and glyphs are
clipped to the client area; a long text area shows its trailing lines. Rendering
uses the current YAAI palette and OS fonts, with no app-provided framebuffer or
kernel pointer. The text-area primitive paints a snapshot; it does not own the
app's document or implement its edits.

Input arrives through receive (call 8), with sender 0 and an eight-byte
`{uint32_t type, value;}` payload:

- Type 1: keyboard byte in value.
- Type 2: activated button ID.
- Type 3: close request, value zero.
- Type 4: client pointer position, x in the upper 16 bits and y in the lower 16.

A close request keeps the surface alive until the task exits; an app can show
its unsaved prompt first. Exit, fault or `kill ID` releases the surface on the
next desktop tick. A forced kill discards unsaved app memory. A full input FIFO
leaves the window alive and logs backpressure; the user can retry. These events
share the existing eight-message mailbox, and sender 0 cannot be forged through
the user send call. The host remains synchronous/cooperative inside the kernel.

user_window.c implements the host, frame validation and lifecycle;
user_process.c provides the two syscall entries; apps.c/desktop.c integrate
input, focus, minimize/maximize and rendering. user_window_test.c verifies
clipping, immutable copies, ownership, cleanup, minimize restoration, and the
real ELF editor's Open/Save/Cancel/Discard paths. user_gui_smoke.py adds QMP
mouse/keyboard input, an upgrade from the previous Terminal Notes build,
standalone reboot and exact saved-file read-back using an isolated disk copy.

### Refreshing shipped sample apps

_app-versions.bin is a reserved 36-byte YAAIFS manifest containing YAAIAP01,
three size/CRC pairs and a CRC of the first 32 bytes. Shipped app files may be
refreshed only when their current bytes match the recorded size/CRC, or when
they match the exact pre-manifest Terminal Notes build (7032 bytes,
CRC32 1d169a67). Modified binaries are retained. Missing files are seeded as
before. An unrecognized manifest is preserved rather than overwritten.
This is update bookkeeping, not authentication or a package-signing scheme.
Normal documents are not selected for replacement. The kernel updater also
copies the independent ELF files to the installed EFI volume before booting it.
