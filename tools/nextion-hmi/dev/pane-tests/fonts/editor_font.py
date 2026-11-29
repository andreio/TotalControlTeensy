#!/usr/bin/env python3
"""
Make a .zi with Nextion Editor's own Font Creator (Tools, Font Generator), for
reference fonts to compare the pane's generator with.

  export NEXTION_COMPILE_HOME=~/.local/share/nextion-compile-mine
  dev/nxed start /scratch/some.HMI          # any scratch project; it is not changed
  dev/pane-tests/fonts/editor_font.py OUT.zi --font "Fira Sans" --height 32 \
        [--encoding ascii] [--bold] [--no-aa] [--range all|ascii|TEXT] [--name NAME]

The editor must already run under `nxed` with the same NEXTION_COMPILE_HOME.
The dialog is driven through its controls by name (form `fontcreat`):
comboBoxFontHeight, comboBoxEncode, comboBoxZiti (typeface), checkBox1 (Bold),
checkBox2 (Anti-aliasing), comboBoxFontState (range), textBoxDataStr (the
characters of "Specified character"), textBoxFontname, button1 (Generate).
"""
import argparse
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
NXED = HERE.parent.parent / "nxed"


def ask(command, check=True):
    result = subprocess.run([sys.executable, str(NXED), "ask", command], capture_output=True, text=True)
    answer = result.stdout.strip()
    if check and (result.returncode or answer.startswith("ERROR")):
        raise SystemExit("nxed %r: %s %s" % (command, answer, result.stderr.strip()))
    return answer


def forms():
    return ask("forms", check=False)


def wait(test, what, seconds=120):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        value = test()
        if value:
            return value
        time.sleep(0.3)
    raise SystemExit("timed out waiting for " + what)


def items(combo):
    found = {}
    for line in ask("get fontcreat/%s Items" % combo).splitlines():
        index, _, rest = line.partition(": ")
        if index.strip().isdigit():
            found[rest.rsplit("<", 1)[0].strip()] = int(index)
    return found


def win(path):
    return "Z:" + str(Path(path).resolve()).replace("/", "\\")


def message_button(text):
    for line in ask("kids MessageForm").splitlines():
        if " Button " in line and "text=%s " % text in line and "visible=True" in line:
            return line.split("name=")[1].split()[0]
    return None


def generate(out, font, height, encoding="ascii", bold=False, aa=True, chars="all", name=None):
    out = Path(out).resolve()
    out.unlink(missing_ok=True)
    if "rsapp.fontcreat " not in forms():
        ask("clickasync main/buttonItem32")
        wait(lambda: "rsapp.fontcreat " in forms(), "the Font Creator")
        time.sleep(1)
    encodings = items("comboBoxEncode")
    ask("combo fontcreat/comboBoxEncode %d" % encodings[encoding])
    heights = items("comboBoxFontHeight")
    if str(height) in heights:
        ask("combo fontcreat/comboBoxFontHeight %d" % heights[str(height)])
    else:
        # "Custom Height" opens the form `inputform` (textBox1, OK is button1).
        ask("combo fontcreat/comboBoxFontHeight %d" % heights["Custom Height"], check=False)
        wait(lambda: "hmitype.inputform " in forms(), "the Custom Height form", 20)
        ask("set inputform/textBox1 Text %d" % height)
        ask("click inputform/button1")
        wait(lambda: "hmitype.inputform " not in forms(), "the Custom Height form to close", 20)
    fonts = items("comboBoxZiti")
    if font not in fonts:
        raise SystemExit("the editor has no typeface %r" % font)
    ask("combo fontcreat/comboBoxZiti %d" % fonts[font])
    ask("set fontcreat/checkBox1 Checked %s" % ("True" if bold else "False"))
    ask("set fontcreat/checkBox2 Checked %s" % ("True" if aa else "False"))
    state = {"ascii": 0, "all": 1}.get(chars, 2)
    ask("combo fontcreat/comboBoxFontState %d" % state)
    if state == 2:
        ask("set fontcreat/textBoxDataStr Text " + chars)
    ask("set fontcreat/textBoxFontname Text " + (name or out.stem))
    ask("clickasync fontcreat/button1")
    wait(lambda: "File name" in ask("dialogs", check=False), "the Save dialog")
    ask("dialogfile " + win(out))
    wait(lambda: "MessageForm " in forms(), "the end of the generation", 600)
    told = ask("text MessageForm/textmessage", check=False)
    ask("click MessageForm/" + (message_button("OK") or "pp2"))
    time.sleep(0.5)
    if "MessageForm " in forms():        # "Add the generated font?"
        no = wait(lambda: message_button("No"), "the No button", 10)
        ask("click MessageForm/" + no)
        time.sleep(0.3)
    if not out.is_file():
        raise SystemExit("the editor wrote no file (%s)" % told)
    return told


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("out")
    parser.add_argument("--font", required=True)
    parser.add_argument("--height", type=int, required=True)
    parser.add_argument("--encoding", default="ascii")
    parser.add_argument("--bold", action="store_true")
    parser.add_argument("--no-aa", action="store_true")
    parser.add_argument("--range", default="all", help='"all", "ascii", or the characters to include')
    parser.add_argument("--name")
    args = parser.parse_args()
    print(generate(args.out, args.font, args.height, args.encoding, args.bold, not args.no_aa, args.range, args.name))


if __name__ == "__main__":
    main()
