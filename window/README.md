# Scar window in Blood (in progress)

The logic is Blood (`../app` plus this folder), the screen is a WebKit view in `view/`, and
`host.c` is the small C layer for the window, the `scar open` socket and Claude Code.
The Qt window in `../gui` stays until this one replaces it.

```sh
window/run.sh          # build if needed, then open
window/build.sh test   # tests
```

`SCAR_PICTURE=out.png` renders off-screen to a PNG and quits; `SCAR_SCRIPT` runs JavaScript first.

Not yet here, compared with the Qt window: the table grid editor, the slash menu, quick capture,
German, the welcome page, and reopening the last page.
