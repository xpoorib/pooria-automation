# Platforms

`pooria-automation doctor` reports what is available on a computer.

| | Windows 10/11 | Linux | macOS |
| --- | --- | --- | --- |
| Files, processes, HTTP, workflows | yes | yes | yes |
| Keyboard and mouse | SendInput | X11 with XTest | Quartz events |
| Clipboard text | yes | X11 | yes |
| Screenshots | GDI | X11 | `screencapture` |
| Windows | Win32 | window managers that follow EWMH | Accessibility |
| Scheduling | Task Scheduler | crontab | crontab |
| Browser | WebDriver | WebDriver | WebDriver |

HTTP needs `curl`, which Windows 10 and later and macOS include.

## Windows

- Windows does not let a normal program send input to one that runs as administrator.
  Start the automation as administrator too if you have to control such a program.
- Input, screenshots and window control need an unlocked, signed-in desktop. A
  scheduled task runs only while its user is signed in.
- Coordinates are physical pixels, also on scaled displays.
- Windows may refuse to bring a window to the front while you are working in another.
  This raises an error.

## Linux

- Desktop functions need an X11 session with `libX11` and `libXtst`. On Wayland,
  programs may not control or capture others, so only windows running through
  XWayland can be reached. Choose an X11 session at sign-in for desktop automation.
- Without a screen, use a virtual one: `xvfb-run pooria-automation run job.pooria`,
  together with a small window manager such as `openbox`.
- Clipboard text is limited to 200 KB.

## macOS

- Allow the terminal (or whatever starts the program) under *System Settings > Privacy &
  Security > Accessibility* for input and windows, and under *Screen Recording* for
  screenshots.
- `crontab` may need *Full Disk Access* for folders such as Documents.
