"""
Components too small for Nextion Editor, and what nextion-compile says when
the editor shows a message instead of opening a project.

  cd tools/nextion-hmi && python3 -m unittest discover tests -v

The editor does not open a project that holds a component less than 2 pixels
wide or high ("Width can not be less than 2", "Height can not be less than
2"); that was found with nextion-compile on copies of the real project. These
tests don't run the editor: they check that `Project.size_problems`,
`hmi check` and the server's save say so, and that nextion-compile reads the
words of the editor's message box and not only its title (with a stand-in for
the agent's answers, taken from what the editor answered).
"""
import contextlib
import importlib.machinery
import importlib.util
import io
import os
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))

from nextion_hmi import Project  # noqa: E402
from nextion_hmi.__main__ import main as hmi  # noqa: E402

SAMPLE = os.path.expanduser("~/.local/share/nextion-hmi-dev/samples/total.HMI")


def load_script(name):
    """One of the tool's commands as a module, leaving no .pyc beside it."""
    loader = importlib.machinery.SourceFileLoader(name.replace("-", "_") + "_under_test",
                                                  str(HERE.parent / name))
    spec = importlib.util.spec_from_loader(loader.name, loader)
    module = importlib.util.module_from_spec(spec)
    writes, sys.dont_write_bytecode = sys.dont_write_bytecode, True
    try:
        loader.exec_module(module)
    finally:
        sys.dont_write_bytecode = writes
    return module


@unittest.skipUnless(os.path.exists(SAMPLE), "no development sample")
class Sizes(unittest.TestCase):
    def test_the_sample_has_none(self):
        self.assertEqual(Project.load(SAMPLE).size_problems(), [])

    def test_width_and_height_under_two(self):
        project = Project.load(SAMPLE)
        main = project.page("main")
        main.component("edit").move(w=1)
        main.component("loop0").move(h=0)
        main.component("copy").move(w=2, h=2)          # the least the editor takes
        problems = project.size_problems()
        self.assertEqual([where for where, _ in problems], ["main.edit", "main.loop0"])
        self.assertTrue(problems[0][1].startswith("1 pixel wide: "), problems[0][1])
        self.assertIn('"Width can not be less than 2"', problems[0][1])
        self.assertTrue(problems[1][1].startswith("0 pixels high: "), problems[1][1])
        self.assertIn('"Height can not be less than 2"', problems[1][1])
        # Not a code mistake: the code checks stay what they were.
        self.assertEqual(project.check(), [])

    def test_components_without_a_size_are_not_looked_at(self):
        project = Project.load(SAMPLE)
        sized = [c for page in project.pages.values() for c in page.components if "w" in c.attributes]
        unsized = [c for page in project.pages.values() for c in page.components if "w" not in c.attributes]
        self.assertTrue(sized and unsized)          # timers and variables have no w
        self.assertEqual(project.size_problems(), [])

    def test_hmi_check_and_set(self):
        with tempfile.TemporaryDirectory() as folder:
            narrow = os.path.join(folder, "narrow.HMI")
            out, err = io.StringIO(), io.StringIO()
            with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
                self.assertEqual(hmi(["set", SAMPLE, "-o", narrow, "main.edit.w=1"]), 0)
            self.assertIn("warning: main.edit is 1 pixel wide", err.getvalue())
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                self.assertEqual(hmi(["check", narrow]), 1)
            self.assertEqual(out.getvalue().splitlines(),
                             ['main.edit: 1 pixel wide: Nextion Editor does not open a project with a '
                              'component less than 2 pixels wide ("Width can not be less than 2")'])
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                self.assertEqual(hmi(["check", SAMPLE]), 0)
            self.assertEqual(out.getvalue(), "no problems found\n")


@unittest.skipUnless(os.path.exists(SAMPLE), "no development sample")
class ServerSave(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.server = load_script("hmi-server")
        self.server.SESSIONS_DIR = Path(self.folder.name) / "sessions"
        self.server.BACKUPS_DIR = Path(self.folder.name) / "backups"
        self.server.warm_compiler = lambda: None
        with open(SAMPLE, "rb") as f:
            self.project = self.server.open_session("total.HMI", f.read())

    def body(self, **sizes):
        """The project as the pane sends it back, with main.edit resized."""
        pages = [dict(page) for page in self.project["pages"]]
        main = next(page for page in pages if page["name"] == "main")
        main["components"] = [dict(c) for c in main["components"]]
        for component in main["components"]:
            if any(a["name"] == "objname" and a["value"] == "edit" for a in component["attributes"]):
                component["attributes"] = [dict(a, value=sizes.get(a["name"], a["value"]))
                                           for a in component["attributes"]]
        return {"session": self.project["session"], "pages": pages,
                "program": self.project["program"], "macros": self.project["macros"]}

    def test_a_save_with_a_component_one_pixel_wide_is_refused(self):
        session = self.server.session_for(self.project["session"])
        before = session.hmi.read_bytes()
        for sizes, word in (({"w": 1}, "1 pixel wide"), ({"h": 1}, "1 pixel high"), ({"w": 0}, "0 pixels wide")):
            with self.assertRaises(self.server.ApiError) as caught:
                self.server.save(self.body(**sizes))
            self.assertEqual(caught.exception.status, 400)
            self.assertIn("main.edit is %s: Nextion Editor does not open" % word, str(caught.exception))
        self.assertEqual(session.hmi.read_bytes(), before)       # nothing was written
        self.assertEqual(session.version, 1)

    def test_two_by_two_is_saved(self):
        answer = self.server.save(self.body(w=2, h=2))
        self.assertEqual(sorted(answer["changes"]), ["main.edit.h", "main.edit.w"])
        saved = Project.load(self.server.session_for(self.project["session"]).hmi)
        edit = saved.page("main").component("edit")
        self.assertEqual((edit.get("w"), edit.get("h")), (2, 2))
        self.assertEqual(edit.get("endx"), edit.get("x") + 1)

    def test_opening_does_not_start_the_editor_when_told_not_to(self):
        server = load_script("hmi-server")
        started = []
        server.threading = type("T", (), {"Thread": lambda *a, **k: started.append(k) or
                                          type("X", (), {"start": lambda self: None})()})
        os.environ["NEXTION_HMI_WARM"] = "0"
        try:
            server.warm_compiler()
            self.assertEqual(started, [])
        finally:
            del os.environ["NEXTION_HMI_WARM"]
        server.warm_compiler()
        self.assertEqual(len(started), 1)


class EditorMessage(unittest.TestCase):
    """What nextion-compile reports when the editor's message box is open.
    The answers are the agent's, word for word, for a project with a
    component one pixel wide."""

    FORMS = ("hmitype.webform name=webform visible=False modal=False hwnd=0x1007a text=\n"
             "HMIFORM.main name=main visible=True modal=False hwnd=0x30160 text=Nextion Editor\n"
             "hmitype.MessageForm name=MessageForm visible=True modal=True hwnd=0x20222 text=MessageForm\n")

    def editor(self, answers):
        compiler = load_script("nextion-compile")
        editor = compiler.Editor()
        asked = []

        def ask(command, timeout=30):
            asked.append(command)
            return answers.get(command, "ERROR: no control " + command.split()[-1])
        editor.ask = ask
        return compiler, editor, asked

    def test_the_words_of_the_message_not_only_its_title(self):
        compiler, editor, _ = self.editor({
            "forms": self.FORMS, "dialogs": "",
            "text MessageForm/label1": "Nextion Editor\n",
            "text MessageForm/textmessage": "Width can not be less than 2\n",
        })
        self.assertEqual(editor.message_form(), "Width can not be less than 2")
        with self.assertRaises(compiler.ProjectError) as caught:
            editor.fail_on_dialog("opening the project")
        self.assertEqual(str(caught.exception),
                         "the editor showed a message while opening the project:\n"
                         "Width can not be less than 2")

    def test_a_title_that_says_something_is_kept(self):
        _, editor, _ = self.editor({
            "forms": self.FORMS,
            "text MessageForm/label1": "Error",
            "text MessageForm/textmessage": "Version\r\nmismatch",
        })
        self.assertEqual(editor.message_form(), "Error: Version mismatch")

    def test_a_message_with_no_readable_text_still_stops_the_compile(self):
        compiler, editor, _ = self.editor({"forms": self.FORMS, "dialogs": "",
                                           "text MessageForm/label1": "Nextion Editor"})
        self.assertEqual(editor.message_form(), "Nextion Editor")
        with self.assertRaises(compiler.ProjectError):
            editor.fail_on_dialog("compiling")

    def test_no_message_no_failure(self):
        _, editor, asked = self.editor({"forms": self.FORMS.replace("MessageForm", "ListMessage"),
                                        "dialogs": ""})
        self.assertEqual(editor.message_form(), "")
        editor.fail_on_dialog("compiling")
        self.assertNotIn("text MessageForm/textmessage", asked)

    def test_a_system_dialog_is_reported_as_before(self):
        compiler, editor, _ = self.editor({
            "forms": self.FORMS.replace("MessageForm", "ListMessage"),
            "dialogs": "dialog: Open\nFile name:\n\ndialog: Nextion Editor\nSomething went wrong\n",
        })
        with self.assertRaises(compiler.ProjectError) as caught:
            editor.fail_on_dialog("compiling")
        self.assertIn("Something went wrong", str(caught.exception))
        self.assertNotIn("File name:", str(caught.exception))


if __name__ == "__main__":
    unittest.main()
