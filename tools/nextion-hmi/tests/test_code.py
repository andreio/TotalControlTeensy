"""
Tests for macros and the code checks. Most need no project file; the
false-alarm test reads every sample it finds (HMI_SAMPLES, a colon-separated
list; by default the development samples and the owner's project), and the
test that compares the language tables with the web pane's reads
code/reference.ts there (HMI_WEB_PANE names the displayEditor folder).

  cd tools/nextion-hmi && python3 -m unittest discover tests -v

The expected messages are the ones the web pane's checker gives for the same
code (its tests hold the same cases), and what is flagged or not is what the
compiler of Nextion Editor 1.68.2 rejected or accepted.
"""
import glob
import os
import re
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

from nextion_hmi import HMIFormatError, Project  # noqa: E402
from nextion_hmi import code as code_module  # noqa: E402
from nextion_hmi.code import (Names, build_macros, check_all, check_code, check_names,  # noqa: E402
                              declared_globals, parse_macros, references_in, split_code,
                              statement_of, tokenize_line)

SAMPLES = [p for p in os.environ.get("HMI_SAMPLES", ":".join(
    sorted(glob.glob(os.path.expanduser("~/.local/share/nextion-hmi-dev/samples/*.HMI")))
    + [os.path.expanduser("~/Documents/TotalTotalController.HMI")])).split(":")
    if os.path.exists(p)]
WEB_PANE = os.environ.get("HMI_WEB_PANE", os.path.expanduser(
    "~/projects/totalcontrol/src/editor/displayEditor"))

# What Nextion Editor 1.68.2 saved after two macros were added to a new project.
SAVED = (b"newcall\r\n0\r\nnewcall1\r\n1\r\nsys0=sys0+1\r\nnewcall2\r\n7\r\nif(sys0>3)\r\n{\r\n"
         b"  goto done\r\n}\r\nsys1=sys0*2\r\ndone:\r\nreturn\r\n")


class Macros(unittest.TestCase):
    def test_editor_saved_macros_round_trip(self):
        macros = parse_macros(SAVED)
        self.assertEqual([name for name, _ in macros], ["newcall", "newcall1", "newcall2"])
        self.assertEqual(macros[0][1], [])
        self.assertEqual(macros[2][1][2], "  goto done")
        self.assertEqual(build_macros(macros), SAVED)

    def test_empty_and_broken_entries(self):
        self.assertEqual(parse_macros(b""), [])
        for bad in (b"name\r\n", b"name\r\n2\r\nonly one line\r\n", b"name\r\n0"):
            with self.assertRaises(HMIFormatError):
                parse_macros(bad)

    def test_names_are_checked(self):
        for bad in ("", "two words", "x" * 15, "a:b", "42"):
            with self.assertRaises(ValueError):
                build_macros([(bad, [])])
        with self.assertRaises(ValueError):
            build_macros([("same", []), ("same", [])])

    def test_blank_lines_are_dropped_like_the_editor_does(self):
        self.assertEqual(split_code("a=1\r\n\r\n  \nb=2\n"), ["a=1", "b=2"])


class Checks(unittest.TestCase):
    def check(self, code, macros=()):
        return check_code(code.split("\n"), set(macros))

    def test_documented_example_is_clean(self):
        code = ("sys0=n0.val%2\nif(sys0==0)\n{\n  goto even// no colon here\n}else\n{\n  goto odd\n}\n"
                "goto end\neven:// landing point\nt0.txt=\"even\"\ngoto end\nodd:\nt0.txt=\"odd\"\n"
                "goto end\nend:\nreturn")
        self.assertEqual(self.check(code), [])

    def test_missing_label_and_macro(self):
        problems = self.check("call blink\ngoto nowhere\ncall known", macros=["known"])
        self.assertEqual([line for line, _ in problems], [1, 2])

    def test_duplicate_label(self):
        self.assertEqual([line for line, _ in self.check("a:\nx=1\na:\ngoto a")], [3])

    def test_text_and_comments_are_not_code(self):
        # "goto x" inside a text constant or a comment is not a jump, and a
        # // inside a text constant does not start a comment.
        self.assertEqual(self.check('t0.txt="goto x"\n//goto y\nt1.txt="http://a" // call z'), [])
        self.assertEqual(len(self.check('t0.txt="//"\ngoto missing')), 1)


def types(line):
    return ["%s:%s" % (t.type, t.text) for t in tokenize_line(line) if t.type != "space"]


class Tokens(unittest.TestCase):
    def test_assignment_comment_text_with_slashes_and_escaped_quote(self):
        self.assertEqual(types('t0.txt="a//b\\""+va0.txt// note'), [
            "name:t0", "punct:.", "attribute:txt", "operator:=", 'text:"a//b\\""', "operator:+",
            "name:va0", "punct:.", "attribute:txt", "comment:// note"])
        # The case the scanner used to misread: \" doesn't end the text.
        self.assertEqual(statement_of('  b28.txt="\\""//x'), 'b28.txt="\\""')
        self.assertEqual(statement_of('t1.txt="\\"C:\\\\DOS>\\""// c'), 't1.txt="\\"C:\\\\DOS>\\""')
        self.assertEqual(statement_of('t1.txt="a\\\\"// "'), 't1.txt="a\\\\"')

    def test_keywords_labels_instructions_system_variables(self):
        self.assertEqual(types("if(sys0>3)"),
                         ["keyword:if", "punct:(", "sysvar:sys0", "operator:>", "number:3", "punct:)"])
        self.assertEqual(types("}else if(dp==1)"),
                         ["punct:}", "keyword:else", "keyword:if", "punct:(", "sysvar:dp",
                          "operator:==", "number:1", "punct:)"])
        self.assertEqual(types("  goto done"), ["keyword:goto", "label:done"])
        self.assertEqual(types("done:// here"), ["label:done", "punct::", "comment:// here"])
        self.assertEqual(types("call blink_all"), ["keyword:call", "macro:blink_all"])
        self.assertEqual(types("return"), ["keyword:return"])
        self.assertEqual(types("page main"), ["instruction:page", "name:main"])
        self.assertEqual(types("covx h0.val,t0.txt,0,0"), [
            "instruction:covx", "name:h0", "punct:.", "attribute:val", "punct:,", "name:t0",
            "punct:.", "attribute:txt", "punct:,", "number:0", "punct:,", "number:0"])
        self.assertEqual(types("doevents"), ["instruction:doevents"])
        self.assertEqual(types("delay=100"), ["sysvar:delay", "operator:=", "number:100"])
        self.assertEqual(types("b0.pic=3"),
                         ["name:b0", "punct:.", "attribute:pic", "operator:=", "number:3"])
        self.assertEqual(types("cls RED"), ["instruction:cls", "constant:RED"])
        self.assertEqual(types("int a=1,b"),
                         ["keyword:int", "name:a", "operator:=", "number:1", "punct:,", "name:b"])

    def test_hex_printh_bytes_arrays(self):
        self.assertEqual(types("n0.val^=0x8005"),
                         ["name:n0", "punct:.", "attribute:val", "operator:^=", "number:0x8005"])
        self.assertEqual(types("printh 00 ff 88//x"),
                         ["instruction:printh", "number:00", "number:ff", "number:88", "comment://x"])
        self.assertEqual(types("p[dp].b[3].val=u[0]")[:4],
                         ["sysvar:p", "punct:[", "sysvar:dp", "punct:]"])
        self.assertEqual(types("x=a/b"), ["name:x", "operator:=", "name:a", "operator:/", "name:b"])
        self.assertEqual(types("x=1//@end"), ["name:x", "operator:=", "number:1", "comment://@end"])
        self.assertTrue(tokenize_line('t0.txt="abc')[-1].open)
        self.assertFalse(tokenize_line('t0.txt="abc"')[-1].open)

    def test_references(self):
        def chains(line):
            return [repr(r) for r in references_in(line)]
        self.assertEqual(chains("covx h0.val,t0.txt,0,0"), ["h0.val", "t0.txt"])
        self.assertEqual(chains("p[loadpageid.val].b[loadcmpid.val].txt=input.txt"),
                         ["p[].b[].txt", "loadpageid.val", "loadcmpid.val", "input.txt"])
        self.assertEqual(chains('t0.txt="x.y"// a.b'), ["t0.txt"])
        self.assertEqual(chains("vis b0,0"), ["b0"])
        self.assertEqual(references_in("vis b0,0")[0].instruction, "vis")
        self.assertEqual(chains("goto done"), [])
        self.assertEqual(chains("main.loop0.aph=127"), ["main.loop0.aph"])
        self.assertEqual(references_in("p[3].n0.val=1")[0].segments[0].index, 3)
        self.assertEqual(declared_globals("int a=1,b //x\r\nbaud=9600\r\nint c"), {"a", "b", "c"})

    @unittest.skipUnless(os.path.exists(os.path.join(WEB_PANE, "code", "reference.ts")),
                         "the web pane's code/reference.ts isn't there")
    def test_language_tables_match_the_web_pane(self):
        with open(os.path.join(WEB_PANE, "code", "reference.ts"), encoding="utf-8") as f:
            text = f.read()

        def table(name):
            body = re.search(r"export const %s\b[^=]*= \[(.*?)\n\]" % name, text, re.S).group(1)
            names = set(re.findall(r'\{ name: "([^"]+)"', body))
            for prefix, first, last in re.findall(r'numbered\("(\w+)", (\d+), (\d+)', body):
                names.update("%s%d" % (prefix, n) for n in range(int(first), int(last) + 1))
            return names
        self.assertEqual(table("INSTRUCTIONS"), code_module.INSTRUCTION_NAMES)
        self.assertEqual(table("SYSTEM_VARIABLES"), code_module.SYSTEM_VARIABLE_NAMES)
        self.assertEqual(table("CONSTANTS"), code_module.CONSTANT_NAMES)
        hex_names = re.search(r"HEX_INSTRUCTIONS[^\[]*\[([^\]]*)\]", text).group(1)
        self.assertEqual(set(re.findall(r'"(\w+)"', hex_names)), code_module.HEX_INSTRUCTIONS)


class SyntaxChecks(unittest.TestCase):
    def messages(self, code, macros=()):
        return ["%d: %s" % problem for problem in check_code(code.split("\n"), set(macros))]

    def test_goto_labels_call_as_before(self):
        self.assertEqual(self.messages("goto a\nb:\nb:\ncall m\ncall ok", ["ok"]), [
            "1: goto a: there is no a: line in this event",
            "3: label b: is already on line 2",
            "4: call m: there is no macro with that name"])
        self.assertEqual(self.messages("if(sys0>3)\n{\n  goto done\n}\nsys1=sys0*2\ndone:\nreturn"), [])
        self.assertEqual(self.messages('//goto x\nt0.txt="goto y"'), [])

    def test_braces(self):
        self.assertEqual(self.messages("if(sys0==1)\n{\nsys1=2"), ["2: { is never closed"])
        self.assertEqual(self.messages("sys1=2\n}"), ["2: } without a { before it"])
        self.assertEqual(self.messages('t0.txt="{"\n// }'), [])
        # The block that was left open is blamed, not the outermost one.
        self.assertEqual(self.messages("if(a==1)\n{\n  while(b<3)\n  {\n    b++\n}"),
                         ["4: { is never closed"])
        self.assertEqual(self.messages("if(a==1)\n{\n  while(b<3)\n  {\n    b++\n  }"),
                         ["2: { is never closed"])
        # Oddly indented but balanced code is fine; oddly indented and
        # unbalanced falls back to counting.
        self.assertEqual(self.messages("if(a==1)\n  {\n b++\n}"), [])
        self.assertEqual(self.messages("if(a==1)\n {\nif(b==1)\n   {\n  }"), ["2: { is never closed"])

    def test_else_and_brace_on_its_own_line(self):
        self.assertEqual(self.messages("if(a==1)\n{\n}else\n{\n}"), [])
        self.assertEqual(self.messages("if(a==1)\n{\n}else if(a==2)\n{\n}"), [])
        self.assertEqual(self.messages("if(sys0==1)\n{\n} else\n{\n}"),
                         ["3: } else: write }else, with no space"])
        self.assertEqual(self.messages("if(sys0==1){\nsys1=2\n}"),
                         ["1: if: the { goes on a line of its own"])
        self.assertEqual(self.messages("while(sys0<3){\nsys0++\n}"),
                         ["1: while: the { goes on a line of its own"])
        self.assertEqual(self.messages("for(sys0=0;sys0<3;sys0++){// x\nsys1++\n}"),
                         ["1: for: the { goes on a line of its own"])
        self.assertEqual(self.messages("if(a==1)\n{\n}else if(a==2){\n}"),
                         ["3: if: the { goes on a line of its own"])

    def test_comment_after_text_ending_in_a_backslash(self):
        # Each of the first three fails to compile ("Invalid Variables"); the
        # compiler takes the quote after the backslash as part of the text.
        lost = ("1: the compiler does not see this // comment, because the text before it "
                "ends in a backslash. Put the comment on a line of its own")
        for line in ('loop0.txt="a\\\\"//x', 'loop0.txt="a\\\\" //x', 'loop0.txt="a\\\\"+"b"//x'):
            self.assertEqual(self.messages(line), [lost], line)
        for line in ('loop0.txt="\\""//x', 'loop0.txt="a\\\\b"//x', 'loop0.txt="a\\\\"', 'loop0.txt="http://a" // c',
                     'loop0.txt="a\\\\"//"'):
            self.assertEqual(self.messages(line), [], line)

    def test_hex_digits_and_open_text(self):
        self.assertEqual(self.messages("sys0=0x123"),
                         ["1: 0x123: hex numbers need an even number of digits (0x0123)"])
        self.assertEqual(self.messages("sys0=0x0123\nprinth 0d 0a\nprinth 1 2"), [])
        self.assertEqual(self.messages('t0.txt="abc'), ['1: the text constant has no closing "'])
        self.assertEqual(self.messages('t0.txt="a\\"b"'), [])
        self.assertEqual(self.messages('b28.txt="\\""//x'), [])
        self.assertEqual(self.messages('t0.txt="a\\\\"//"'), [])
        self.assertEqual(self.messages('t0.txt="a\\"'), ['1: the text constant has no closing "'])

    def test_problems_come_in_line_then_column_order(self):
        self.assertEqual(self.messages('}\nx=0x1+0x123+"a\ngoto z'), [
            "1: } without a { before it",
            "2: 0x1: hex numbers need an even number of digits (0x01)",
            "2: 0x123: hex numbers need an even number of digits (0x0123)",
            '2: the text constant has no closing "',
            "3: goto z: there is no z: line in this event"])


class NameChecks(unittest.TestCase):
    # Two pages as in the owner's project: loop0 on main, loop4 only on
    # performance and local there; gv is global on performance.
    NAMES = Names([("main", [("main", 0), ("loop0", 0), ("m0", 0), ("va0", 0)]),
                   ("performance", [("xyz", 0), ("loop4", 0), ("gv", 1), ("old", None)])],
                  "int counter=0,flag //x\r\nbaud=9600\r\npage 0\r\n")

    def messages(self, code, page=0):
        return ["%d: %s" % problem for problem in check_names(code.split("\n"), self.NAMES, page)]

    def test_unknown_name_before_a_dot(self):
        self.assertEqual(self.messages("nosuch.val=1"),
                         ["1: nosuch: there is no component or page with that name"])
        self.assertEqual(self.messages("loop0.aph=127\nmain.loop0.aph=1\nsys0.x=1\ncounter.x=1"), [])
        self.assertEqual(self.messages("x=nosuch.val+loop0.val+other.val"), [
            "1: nosuch: there is no component or page with that name",
            "1: other: there is no component or page with that name"])
        self.assertEqual(self.messages("loop4.aph=1"),
                         ["1: loop4: there is no component or page with that name"])
        self.assertEqual(self.messages("loop4.aph=1", page=1), [])

    def test_component_of_a_named_page(self):
        self.assertEqual(self.messages("performance.nosuch.val=1"),
                         ["1: nosuch: page performance has no component with that name"])
        self.assertEqual(self.messages("main.nosuch.val=1", page=1),
                         ["1: nosuch: page main has no component with that name"])
        # The page's own name in front is checked the same way (the compiler
        # rejects main.nosuch.val inside main and accepts main.loop0.aph there,
        # whatever loop0's scope).
        self.assertEqual(self.messages("main.nosuch.val=1"),
                         ["1: nosuch: page main has no component with that name"])
        self.assertEqual(self.messages("main.loop0.aph=127"), [])
        self.assertEqual(self.messages("performance.loop4.aph=127"), [
            "1: performance.loop4 is local to its page. Set its vscope to global to use it "
            "from another page"])
        self.assertEqual(self.messages("performance.loop4.aph=127", page=1), [])
        self.assertEqual(self.messages("performance.gv.val=1\nperformance.old.val=1"), [])
        # page.attribute is not looked into.
        self.assertEqual(self.messages("performance.bco=0\nmain.bco=0"), [])

    def test_what_is_never_flagged(self):
        self.assertEqual(self.messages("p[0].nosuch.val=1\nb[3].aph=1\np[dp].b[2].val=u[0]"), [])
        self.assertEqual(self.messages('loop0.txt="nosuch.val"// nosuch.val'), [])
        self.assertEqual(self.messages("sys0=nosuch\nnosuch=1\nflag.x=1\nrtc0.x=2"), [])

    def test_outside_a_page(self):
        self.assertEqual(self.messages("loop0.aph=1", page=None), [
            "1: loop0: not a page. Code outside a page names the page first, as in page.loop0"])
        self.assertEqual(self.messages("p[dp].loop0.aph=1\nsys0=dp\nperformance.gv.val=1", page=None), [])
        self.assertEqual(self.messages("main.loop0.aph=1", page=None), [
            "1: main.loop0 is local to its page. Set its vscope to global to use it from here"])

    def test_ref_click_vis_tsw(self):
        self.assertEqual(self.messages(
            "vis nosuch,0\nclick loop0,1\nref 0\ntsw 255,0\nref main\nvis sys0,1\nvis counter,1"),
            ["1: vis nosuch: there is no component with that name on this page"])
        self.assertEqual(self.messages("click nosuch,1\nref nosuch\ntsw nosuch,1//x"), [
            "1: click nosuch: there is no component with that name on this page",
            "2: ref nosuch: there is no component with that name on this page",
            "3: tsw nosuch: there is no component with that name on this page"])
        # Only the first parameter, and only when it is a plain name.
        self.assertEqual(self.messages("vis b[3],0\nvis nosuch.val,0\nclick loop0,nosuch\nvisx=1"),
                         ["2: nosuch: there is no component or page with that name"])
        self.assertEqual(self.messages("vis loop0,0", page=None), [
            "1: vis loop0: code outside a page can't name a component here (its id works)"])
        self.assertEqual(self.messages("vis 3,0\nref 0", page=None), [])

    def test_check_all_merges_in_line_order(self):
        found = check_all("nosuch.val=0x1\n}\nvis nosuch,0".split("\n"), set(), self.NAMES, 0)
        self.assertEqual(found, [
            (1, "nosuch: there is no component or page with that name"),
            (1, "0x1: hex numbers need an even number of digits (0x01)"),
            (2, "} without a { before it"),
            (3, "vis nosuch: there is no component with that name on this page")])


@unittest.skipUnless(SAMPLES, "no sample .HMI file found")
class ProjectCheck(unittest.TestCase):
    def test_no_false_alarm_anywhere_in_the_samples(self):
        # Every sample compiles in Nextion Editor, so nothing may be flagged.
        for path in SAMPLES:
            self.assertEqual(Project.load(path).check(), [], path)

    def test_mistakes_are_found_where_they_are(self):
        project = Project.load(SAMPLES[0])
        page = next(iter(project.pages.values()))
        component = next(c for c in page.components[1:] if c.events)
        section = next(iter(component.events))
        other = [p for p in project.pages.values() if p is not page]
        component.set_event_code(section, "nosuch_x.val=1\nvis nosuch_y,0\nif(sys0==1){\n}")
        if project.startup_script is not None:
            project.startup_script = project.startup_script + "%s.val=1\r\n" % component.name
        where = "%s.%s %s" % (page.name, component.name, section)
        expected = [
            (where, 1, "nosuch_x: there is no component or page with that name"),
            (where, 2, "vis nosuch_y: there is no component with that name on this page"),
            (where, 3, "if: the { goes on a line of its own")]
        found = project.check()
        self.assertEqual([p for p in found if p[0] == where], expected)
        if project.startup_script is not None and not any(p.name == component.name for p in other):
            program = [p for p in found if p[0] == "Program.s"]
            self.assertEqual(len(program), 1)
            self.assertIn("not a page", program[0][2])


if __name__ == "__main__":
    unittest.main()
