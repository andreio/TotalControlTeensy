// Automation agent that runs inside Nextion Editor, so that nextion-compile can
// drive the editor with no window on screen, and dev/nxed can explore it.
//
// The .NET runtime loads it into the editor because nextion-compile sets the
// APPDOMAIN_MANAGER_ASM / APPDOMAIN_MANAGER_TYPE environment variables. The
// agent takes commands from files in %NXHOOK_DIR%: the host writes cmd.txt,
// the agent runs the command on the editor's UI thread and writes out.txt.
// While it runs there is a file "alive" in that folder, rewritten at every
// command. With NXHOOK_IDLE_EXIT=<seconds> the agent ends the editor when no
// command has come for that long, so an editor kept running between compiles
// doesn't stay around forever.
//
// It only works through the editor's user interface objects: it finds forms,
// controls and toolbar or menu items by name, reads and sets their public
// members by reflection, raises their click, and posts the window messages a
// mouse or keyboard would. It doesn't call the editor's internals.
//
// Built by nextion-compile with the Wine prefix's .NET 3.5 csc: C# 3, the
// .NET 2.0 runtime, and only System.Windows.Forms and System.Drawing
// referenced (so no LINQ).
//
// Commands
//
//   ping                          is the agent alive
//   exit                          end the process, without the editor's exit prompts
//
//  forms and system dialogs
//   forms                         open forms: type, Name, bounds, Text
//   close [FORM]                  close a form (the first one if none is named)
//   dialogs                       system dialogs (message boxes, file dialogs) and their texts
//   press BUTTON-TEXT             press a button of a system dialog
//   dialogfile TEXT               type TEXT into the file-name box of a system
//                                 Open/Save dialog and press its default button
//
//  looking
//   dump [filter]                 the tree of controls and toolbar/menu items
//   kids PATH                     a control's child controls as #0, #1, ... (for path steps)
//   text PATH                     Text of a control or item
//   members PATH [filter]         public members with their values; a filter starting
//                                 with + includes the framework's own members
//   get PATH [EXPR]               the value EXPR leads to; a collection is listed item by item
//   grid PATH                     the rows of a DataGridView, one line each, cells tab-separated
//   shot FILE[|FORM]              render a form to a PNG file (the newest form if none is named)
//   shotc FILE|PATH               render one control to a PNG file
//   saveimg FILE|PATH|EXPR        save the Image that EXPR leads to (a public property or
//                                 field such as BackgroundImage) as a PNG file
//
//  acting
//   click PATH                    raise a control's or item's click
//   clickasync PATH               the same without waiting for the click to finish, for
//                                 items that open a modal dialog (click would sit out
//                                 its 3 s time limit)
//   clickn PATH N                 click the N-th (from 0) innermost item inside PATH, for
//                                 items that have no Name
//   set PATH EXPR VALUE           set a public property or field (setx is the same command)
//   call PATH METHOD [ARG|ARG...] call a public method; METHOD may be a dotted EXPR ending
//                                 in the method name
//   mouse PATH ACTION X Y         post mouse messages to a control; ACTION is click,
//                                 dblclick, rclick, down, up, move or drag
//   key PATH VK                   post a key press (virtual key code, decimal) to a control
//   post PATH MSG WPARAM LPARAM   post any window message to a control (decimal or 0x..)
//   cell PATH ROW COL VALUE       type VALUE into a DataGridView cell, as an edit by hand does
//   cellclick PATH ROW COL [dblclick]   mouse click in the middle of a DataGridView cell
//   combo PATH INDEX              choose a combo box item as picking it from its dropdown does
//
// PATH is a control or item Name (or failing that its Text), optionally inside
// others: "main/tbianyi", "comcodeadmin1/bar1/buttonItem1". The first step may
// be a form's Name. A step "#N" is the N-th child control of the step before
// it (see kids), for controls without a Name: "TFTEDIT0/#3".
//
// PATH@EXPR goes on from what PATH found through public members: EXPR is a
// dotted chain of property or field names, each optionally indexed, as in
// "TFTEDIT0@allobjedits[3]" or "dataGridView1@Rows[2].Cells[1]". The EXPR
// argument of get, set, call and saveimg is written the same way.
//
// File arguments are Windows paths as the editor sees them (Z:\Users\...).
using System;
using System.Collections;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Windows.Forms;

public class NxHook : AppDomainManager
{
    static string dir;
    static int started;

    public override void InitializeNewDomain(AppDomainSetup setup)
    {
        try
        {
            dir = Environment.GetEnvironmentVariable("NXHOOK_DIR");
            if (string.IsNullOrEmpty(dir)) return;
            Log("domain " + AppDomain.CurrentDomain.Id + " '" + AppDomain.CurrentDomain.FriendlyName + "' base=" + AppDomain.CurrentDomain.BaseDirectory);
            if (Interlocked.Exchange(ref started, 1) == 0)
            {
                Thread t = new Thread(Loop); t.IsBackground = true; t.Name = "NxHook"; t.Start();
            }
        }
        catch { }
    }

    static string alivePath;

    // Ends the process without running the app's own exit prompts.
    static void Exit()
    {
        try { File.Delete(alivePath); } catch { }
        Environment.Exit(0);
    }

    static void Log(string s)
    {
        try { File.AppendAllText(Path.Combine(dir, "hook.log"), DateTime.Now.ToString("HH:mm:ss.fff") + " " + s + "\r\n"); } catch { }
    }

    static void Loop()
    {
        string id = AppDomain.CurrentDomain.Id.ToString();
        string cmdPath = Path.Combine(dir, "cmd.txt");
        alivePath = Path.Combine(dir, "alive");
        int idleLimit = 0;
        try { idleLimit = int.Parse(Environment.GetEnvironmentVariable("NXHOOK_IDLE_EXIT") ?? "0"); } catch { }
        try { File.WriteAllText(alivePath, id); } catch { }
        while (true)
        {
            Thread.Sleep(25);
            try
            {
                if (!File.Exists(cmdPath))
                {
                    if (idleLimit > 0 && (DateTime.UtcNow - File.GetLastWriteTimeUtc(alivePath)).TotalSeconds > idleLimit)
                    {
                        Log("no command for " + idleLimit + " s: exit");
                        Exit();
                    }
                    continue;
                }
                File.WriteAllText(alivePath, id);
                string first = null;
                try { first = File.ReadAllText(cmdPath).Trim(); } catch { continue; }
                string taken = Path.Combine(dir, "cmd." + id + ".taken");
                try { File.Delete(taken); File.Move(cmdPath, taken); } catch { continue; }
                string result;
                try { result = Run(first); } catch (Exception e) { result = "ERROR " + e; }
                string tmp = Path.Combine(dir, "out.tmp");
                File.WriteAllText(tmp, result, new UTF8Encoding(false));
                string outPath = Path.Combine(dir, "out.txt");
                File.Delete(outPath); File.Move(tmp, outPath);
            }
            catch (Exception e) { Log("loop: " + e.Message); }
        }
    }

    delegate bool EnumProc(IntPtr hwnd, IntPtr lparam);
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc cb, IntPtr lparam);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr parent, EnumProc cb, IntPtr lparam);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint pid);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr hwnd);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr hwnd, StringBuilder sb, int max);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowText(IntPtr hwnd, StringBuilder sb, int max);
    [DllImport("user32.dll")] static extern bool PostMessage(IntPtr hwnd, uint msg, IntPtr wp, IntPtr lp);
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr hwnd, uint msg, IntPtr wp, IntPtr lp);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr SendMessageTimeout(IntPtr hwnd, uint msg, IntPtr wp, string lp, uint flags, uint timeout, out IntPtr result);
    [DllImport("user32.dll")] static extern int GetDlgCtrlID(IntPtr hwnd);
    [DllImport("user32.dll")] static extern IntPtr GetParent(IntPtr hwnd);

    static string WinText(IntPtr h) { StringBuilder sb = new StringBuilder(2048); GetWindowText(h, sb, 2048); return sb.ToString(); }
    static string WinClass(IntPtr h) { StringBuilder sb = new StringBuilder(256); GetClassName(h, sb, 256); return sb.ToString(); }

    // Message boxes and other system dialogs of this process. They aren't
    // WinForms forms, so they don't show up in Application.OpenForms.
    static List<IntPtr> Dialogs()
    {
        List<IntPtr> list = new List<IntPtr>();
        uint me = (uint)System.Diagnostics.Process.GetCurrentProcess().Id;
        EnumWindows(delegate(IntPtr h, IntPtr l)
        {
            uint pid; GetWindowThreadProcessId(h, out pid);
            if (pid == me && IsWindowVisible(h) && WinClass(h) == "#32770") list.Add(h);
            return true;
        }, IntPtr.Zero);
        return list;
    }

    static string DescribeDialogs()
    {
        StringBuilder sb = new StringBuilder();
        foreach (IntPtr d in Dialogs())
        {
            sb.Append("dialog: ").Append(WinText(d)).Append('\n');
            EnumChildWindows(d, delegate(IntPtr h, IntPtr l)
            {
                string text = WinText(h);
                if (text != "") sb.Append("  ").Append(WinClass(h)).Append(": ").Append(text.Replace("\r", "").Replace("\n", "\\n")).Append('\n');
                return true;
            }, IntPtr.Zero);
        }
        return sb.ToString();
    }

    static string PressDialogButton(string want)
    {
        string result = "ERROR no dialog button '" + want + "'";
        foreach (IntPtr d in Dialogs())
            EnumChildWindows(d, delegate(IntPtr h, IntPtr l)
            {
                if (WinClass(h) == "Button" && string.Equals(WinText(h).Replace("&", ""), want, StringComparison.OrdinalIgnoreCase))
                {
                    PostMessage(h, 0xF5, IntPtr.Zero, IntPtr.Zero);  // BM_CLICK
                    result = "ok pressed " + want + " in '" + WinText(d) + "'";
                    return false;
                }
                return true;
            }, IntPtr.Zero);
        return result;
    }

    // The file-name box of a system file dialog is the only Edit control in it
    // (inside a ComboBoxEx32 in the Explorer-style dialog). Set its text, then
    // press the default button (id 1: Open or Save).
    static string DialogFile(string text)
    {
        foreach (IntPtr d in Dialogs())
        {
            IntPtr edit = IntPtr.Zero, ok = IntPtr.Zero;
            EnumChildWindows(d, delegate(IntPtr h, IntPtr l)
            {
                string cls = WinClass(h);
                if (cls == "Edit" && edit == IntPtr.Zero) edit = h;
                if (cls == "Button" && GetDlgCtrlID(h) == 1) ok = h;
                return true;
            }, IntPtr.Zero);
            if (edit == IntPtr.Zero || ok == IntPtr.Zero) continue;
            IntPtr r;
            SendMessageTimeout(edit, 0x000C, IntPtr.Zero, text, 2, 5000, out r);  // WM_SETTEXT, SMTO_ABORTIFHUNG
            PostMessage(ok, 0xF5, IntPtr.Zero, IntPtr.Zero);  // BM_CLICK
            return "ok '" + WinText(ok).Replace("&", "") + "' with " + text;
        }
        return "ERROR no file dialog";
    }

    static int FormCount() { try { return Application.OpenForms.Count; } catch { return 0; } }

    static Form[] Forms()
    {
        List<Form> list = new List<Form>();
        try { foreach (Form f in Application.OpenForms) list.Add(f); } catch { }
        return list.ToArray();
    }

    delegate string Work();

    // Run on the UI thread. If the UI thread doesn't finish in time (for
    // example the action opened a modal dialog), report that instead of hanging.
    static string OnUi(Form anchor, int timeoutMs, Work work)
    {
        string result = null; Exception error = null;
        ManualResetEvent done = new ManualResetEvent(false);
        anchor.BeginInvoke((MethodInvoker)delegate
        {
            try { result = work(); } catch (Exception e) { error = e is TargetInvocationException && e.InnerException != null ? e.InnerException : e; }
            done.Set();
        });
        if (!done.WaitOne(timeoutMs, false)) return "PENDING (UI thread still busy after " + timeoutMs + " ms)";
        return error != null ? "ERROR " + error : result;
    }

    static string Run(string line)
    {
        string cmd = line, arg = "";
        int sp = line.IndexOf(' ');
        if (sp > 0) { cmd = line.Substring(0, sp); arg = line.Substring(sp + 1).Trim(); }
        if (cmd == "ping") return "pong domain=" + AppDomain.CurrentDomain.Id + " forms=" + FormCount();
        if (cmd == "dialogs") return DescribeDialogs();
        if (cmd == "press") return PressDialogButton(arg);
        if (cmd == "dialogfile") return DialogFile(arg);
        Form[] forms = Forms();
        if (forms.Length == 0) return "ERROR no forms";
        Form anchor = forms[0];
        string[] p;
        switch (cmd)
        {
            case "forms":
                return OnUi(anchor, 5000, delegate
                {
                    StringBuilder sb = new StringBuilder();
                    foreach (Form f in Forms())
                        sb.AppendFormat("{0} name={1} visible={2} modal={3} hwnd=0x{4:x} bounds={5} text={6}\n", f.GetType().FullName, f.Name, f.Visible, f.Modal, f.Handle.ToInt64(), f.Bounds, f.Text);
                    return sb.ToString();
                });
            case "dump":
                return OnUi(anchor, 30000, delegate
                {
                    StringBuilder sb = new StringBuilder();
                    foreach (Form f in Forms()) DumpControl(f, 0, sb, arg);
                    return sb.ToString();
                });
            case "click":
                return OnUi(anchor, 3000, delegate
                {
                    object target = Find(arg);
                    if (target == null) return Nothing(arg);
                    return Click(target);
                });
            case "clickasync":
                return OnUi(anchor, 3000, delegate
                {
                    object target = Find(arg);
                    if (target == null) return Nothing(arg);
                    anchor.BeginInvoke((MethodInvoker)delegate
                    {
                        try { Click(target); } catch (Exception e) { Log("clickasync " + arg + ": " + e.Message); }
                    });
                    return "ok click posted to " + Describe(target);
                });
            case "clickn":
                p = arg.Split(' ');
                return OnUi(anchor, 3000, delegate
                {
                    object target = Find(p[0]);
                    if (target == null) return Nothing(p[0]);
                    List<object> leaves = new List<object>();
                    Leaves(target, leaves, 6);
                    int n = int.Parse(p[1]);
                    if (n < 0 || n >= leaves.Count) return "ERROR " + p[0] + " has " + leaves.Count + " items";
                    return Click(leaves[n]);
                });
            case "text":
                return OnUi(anchor, 5000, delegate
                {
                    object target = Find(arg);
                    if (target == null) return Nothing(arg);
                    return Convert.ToString(Get(target, "Text"));
                });
            case "kids":
                return OnUi(anchor, 10000, delegate
                {
                    Control c = Find(arg) as Control;
                    if (c == null) return NoControl(arg);
                    StringBuilder sb = new StringBuilder();
                    for (int i = 0; i < c.Controls.Count; i++)
                        sb.Append('#').Append(i).Append(' ').Append(Describe(c.Controls[i])).Append(" bounds=").Append(c.Controls[i].Bounds).Append('\n');
                    return sb.ToString();
                });
            case "members":
                p = arg.Split(new char[] { ' ' }, 2);
                return OnUi(anchor, 20000, delegate
                {
                    object target = Find(p[0]);
                    if (target == null) return Nothing(p[0]);
                    return Members(target, p.Length > 1 ? p[1] : "");
                });
            case "get":
                p = arg.Split(new char[] { ' ' }, 2);
                return OnUi(anchor, 20000, delegate
                {
                    object target = Find(p[0]);
                    if (target == null) return Nothing(p[0]);
                    return Listing(Eval(target, p.Length > 1 ? p[1] : ""));
                });
            case "set":
            case "setx":
                p = arg.Split(new char[] { ' ' }, 3);
                return OnUi(anchor, 5000, delegate
                {
                    object target = Find(p[0]);
                    if (target == null) return Nothing(p[0]);
                    if (p.Length < 2) return "ERROR set PATH EXPR VALUE";
                    string name; object owner = Owner(target, p[1], out name);
                    string value = p.Length > 2 ? p[2] : "";
                    PropertyInfo pi = owner.GetType().GetProperty(name, BindingFlags.Public | BindingFlags.Instance);
                    if (pi != null) { pi.SetValue(owner, ConvertTo(value, pi.PropertyType), null); return "ok"; }
                    FieldInfo fi = owner.GetType().GetField(name, BindingFlags.Public | BindingFlags.Instance);
                    if (fi != null) { fi.SetValue(owner, ConvertTo(value, fi.FieldType)); return "ok"; }
                    return "ERROR no public member " + name + " on " + owner.GetType().FullName;
                });
            case "call":
                p = arg.Split(new char[] { ' ' }, 3);
                return OnUi(anchor, 8000, delegate
                {
                    object target = Find(p[0]);
                    if (target == null) return Nothing(p[0]);
                    if (p.Length < 2) return "ERROR call PATH METHOD [ARG|ARG...]";
                    string name; object owner = Owner(target, p[1], out name);
                    string[] args = p.Length > 2 ? p[2].Split('|') : new string[0];
                    foreach (MethodInfo mi in owner.GetType().GetMethods(BindingFlags.Public | BindingFlags.Instance))
                    {
                        if (mi.Name != name || mi.GetParameters().Length != args.Length) continue;
                        object[] values = new object[args.Length];
                        try { for (int i = 0; i < args.Length; i++) values[i] = ConvertTo(args[i], mi.GetParameters()[i].ParameterType); }
                        catch { continue; }
                        object r = mi.Invoke(owner, values);
                        return "ok " + Listing(r);
                    }
                    return "ERROR no public method " + name + " taking " + args.Length + " such arguments";
                });
            case "mouse":
                p = arg.Split(' ');
                return OnUi(anchor, 5000, delegate
                {
                    Control c = Find(p[0]) as Control;
                    if (c == null) return NoControl(p[0]);
                    if (p.Length < 4) return "ERROR mouse PATH ACTION X Y";
                    int x = int.Parse(p[2]), y = int.Parse(p[3]);
                    IntPtr h = c.Handle, lp = MouseLParam(x, y);
                    // WM_MOUSEMOVE 0x200, WM_LBUTTONDOWN/UP/DBLCLK 0x201/0x202/0x203, WM_RBUTTONDOWN/UP 0x204/0x205
                    switch (p[1])
                    {
                        case "move": PostMessage(h, 0x200, IntPtr.Zero, lp); break;
                        case "down": PostMessage(h, 0x200, IntPtr.Zero, lp); PostMessage(h, 0x201, (IntPtr)1, lp); break;
                        case "drag": PostMessage(h, 0x200, (IntPtr)1, lp); break;
                        case "up": PostMessage(h, 0x202, IntPtr.Zero, lp); break;
                        case "click": PostMessage(h, 0x200, IntPtr.Zero, lp); PostMessage(h, 0x201, (IntPtr)1, lp); PostMessage(h, 0x202, IntPtr.Zero, lp); break;
                        case "dblclick": PostMessage(h, 0x200, IntPtr.Zero, lp); PostMessage(h, 0x201, (IntPtr)1, lp); PostMessage(h, 0x202, IntPtr.Zero, lp); PostMessage(h, 0x203, (IntPtr)1, lp); PostMessage(h, 0x202, IntPtr.Zero, lp); break;
                        case "rclick": PostMessage(h, 0x200, IntPtr.Zero, lp); PostMessage(h, 0x204, (IntPtr)2, lp); PostMessage(h, 0x205, IntPtr.Zero, lp); break;
                        default: return "ERROR unknown mouse action " + p[1];
                    }
                    return "ok " + p[1] + " at " + x + "," + y + " on " + Describe(c);
                });
            case "key":
                p = arg.Split(' ');
                return OnUi(anchor, 5000, delegate
                {
                    Control c = Find(p[0]) as Control;
                    if (c == null) return NoControl(p[0]);
                    int vk = int.Parse(p[1]);
                    PostMessage(c.Handle, 0x100, (IntPtr)vk, IntPtr.Zero); PostMessage(c.Handle, 0x101, (IntPtr)vk, IntPtr.Zero);  // WM_KEYDOWN, WM_KEYUP
                    return "ok key " + vk;
                });
            case "post":
                p = arg.Split(' ');
                return OnUi(anchor, 5000, delegate
                {
                    Control c = Find(p[0]) as Control;
                    if (c == null) return NoControl(p[0]);
                    if (p.Length < 4) return "ERROR post PATH MSG WPARAM LPARAM";
                    long[] n = new long[3];
                    for (int i = 0; i < 3; i++) n[i] = p[i + 1].StartsWith("0x") ? Convert.ToInt64(p[i + 1].Substring(2), 16) : long.Parse(p[i + 1]);
                    PostMessage(c.Handle, (uint)n[0], (IntPtr)n[1], (IntPtr)n[2]);
                    return "ok posted";
                });
            case "grid":
                return OnUi(anchor, 20000, delegate
                {
                    DataGridView g = Find(arg) as DataGridView;
                    if (g == null) return "ERROR no grid named '" + arg + "'";
                    StringBuilder sb = new StringBuilder();
                    for (int r = 0; r < g.Rows.Count; r++)
                    {
                        DataGridViewRow row = g.Rows[r];
                        sb.Append(r).Append(row.Visible ? "" : " (hidden)");
                        foreach (DataGridViewCell cell in row.Cells)
                        {
                            sb.Append("\t").Append(Show(cell.Value));
                            if (cell.ColumnIndex > 0) sb.Append(cell.ReadOnly ? " (ro)" : "").Append(" <").Append(cell.GetType().Name.Replace("DataGridView", "")).Append(cell.Value != null ? ":" + cell.Value.GetType().Name : "").Append(">")
                                .Append(" fg=").Append(cell.InheritedStyle.ForeColor.Name);
                        }
                        if (row.Tag != null) sb.Append("\ttag=").Append(Show(row.Tag));
                        sb.Append('\n');
                    }
                    return sb.ToString();
                });
            case "cell":
                p = arg.Split(new char[] { ' ' }, 4);
                return OnUi(anchor, 8000, delegate
                {
                    DataGridView g = Find(p[0]) as DataGridView;
                    if (g == null) return "ERROR no grid named '" + p[0] + "'";
                    DataGridViewCell cell = g.Rows[int.Parse(p[1])].Cells[int.Parse(p[2])];
                    g.CurrentCell = cell;
                    if (!g.BeginEdit(true)) return "ERROR the cell didn't enter edit mode (current " + Show(cell.Value) + ")";
                    if (g.EditingControl == null) return "ERROR no editing control";
                    g.EditingControl.Text = p.Length > 3 ? p[3] : "";
                    g.NotifyCurrentCellDirty(true);
                    bool ok = g.EndEdit();
                    return (ok ? "ok" : "ERROR EndEdit refused") + " now " + Show(cell.Value);
                });
            case "cellclick":
                p = arg.Split(' ');
                return OnUi(anchor, 5000, delegate
                {
                    DataGridView g = Find(p[0]) as DataGridView;
                    if (g == null) return "ERROR no grid named '" + p[0] + "'";
                    int row = int.Parse(p[1]), col = int.Parse(p[2]);
                    Rectangle r = g.GetCellDisplayRectangle(col, row, true);
                    if (r.Width == 0 || r.Height == 0)
                    {
                        g.FirstDisplayedScrollingRowIndex = row;
                        r = g.GetCellDisplayRectangle(col, row, true);
                    }
                    if (r.Width == 0 || r.Height == 0) return "ERROR the cell isn't displayed";
                    IntPtr h = g.Handle, lp = MouseLParam(r.X + r.Width / 2, r.Y + r.Height / 2);
                    PostMessage(h, 0x200, IntPtr.Zero, lp); PostMessage(h, 0x201, (IntPtr)1, lp); PostMessage(h, 0x202, IntPtr.Zero, lp);
                    if (p.Length > 3 && p[3] == "dblclick") { PostMessage(h, 0x203, (IntPtr)1, lp); PostMessage(h, 0x202, IntPtr.Zero, lp); }
                    return "ok clicked cell " + row + "," + col + " at " + r;
                });
            case "combo":
                // CB_SETCURSEL, then the notifications the control sends its
                // parent when an item is picked with the mouse.
                p = arg.Split(' ');
                return OnUi(anchor, 5000, delegate
                {
                    ComboBox c = Find(p[0]) as ComboBox;
                    if (c == null) return "ERROR no combo box named '" + p[0] + "'";
                    int index = int.Parse(p[1]);
                    if (index < 0 || index >= c.Items.Count) return "ERROR the combo box has " + c.Items.Count + " items";
                    SendMessage(c.Handle, 0x14E, (IntPtr)index, IntPtr.Zero);
                    int id = GetDlgCtrlID(c.Handle);
                    // CBN_SELENDOK, CBN_CLOSEUP, CBN_SELCHANGE: the order a pick with the mouse gives
                    foreach (int code in new int[] { 9, 8, 1 })
                        PostMessage(GetParent(c.Handle), 0x111, (IntPtr)((code << 16) | (id & 0xFFFF)), c.Handle);
                    return "ok chose " + index + ": " + Convert.ToString(c.Items[index]);
                });
            case "shot":
                p = arg.Split('|');
                return OnUi(anchor, 20000, delegate
                {
                    Form[] fs = Forms(); Form f = fs[fs.Length - 1];
                    if (p.Length > 1) foreach (Form x in fs) if (x.Name == p[1] || x.Text == p[1]) f = x;
                    return "ok " + Render(f, p[0]) + " " + f.Text;
                });
            case "shotc":
                p = arg.Split('|');
                return OnUi(anchor, 20000, delegate
                {
                    if (p.Length < 2) return "ERROR shotc FILE|PATH";
                    Control c = Find(p[1]) as Control;
                    if (c == null) return NoControl(p[1]);
                    return "ok " + Render(c, p[0]);
                });
            case "saveimg":
                p = arg.Split('|');
                return OnUi(anchor, 20000, delegate
                {
                    if (p.Length < 3) return "ERROR saveimg FILE|PATH|EXPR";
                    object target = Find(p[1]);
                    if (target == null) return Nothing(p[1]);
                    Image img = Eval(target, p[2]) as Image;
                    if (img == null) return "ERROR " + p[2] + " holds no image";
                    using (Bitmap b = new Bitmap(img)) b.Save(p[0], System.Drawing.Imaging.ImageFormat.Png);
                    return "ok " + img.Width + "x" + img.Height;
                });
            case "close":
                return OnUi(anchor, 3000, delegate
                {
                    Form[] fs = Forms(); Form f = fs[0];
                    if (arg != "") foreach (Form x in fs) if (x.Name == arg || x.Text == arg) f = x;
                    f.Close();
                    return "closed " + f.Name;
                });
            case "exit":
                Exit(); return "";
        }
        return "ERROR unknown command " + cmd;
    }

    static string Nothing(string path) { return "ERROR nothing named '" + path + "'"; }
    static string NoControl(string path) { return "ERROR no control named '" + path + "'"; }

    static string Render(Control c, string file)
    {
        using (Bitmap b = new Bitmap(c.Width, c.Height))
        {
            c.DrawToBitmap(b, new Rectangle(0, 0, c.Width, c.Height));
            b.Save(file, System.Drawing.Imaging.ImageFormat.Png);
        }
        return c.Width + "x" + c.Height;
    }

    static IntPtr MouseLParam(int x, int y) { return (IntPtr)((y << 16) | (x & 0xFFFF)); }

    // ---- the tree of controls and items ----------------------------------

    // A public property's value, or null if there is none or it can't be
    // read. For walking the tree, where most objects lack most properties.
    static object Get(object o, string prop)
    {
        try
        {
            PropertyInfo pi = o.GetType().GetProperty(prop, BindingFlags.Public | BindingFlags.Instance);
            return pi == null || pi.GetIndexParameters().Length > 0 ? null : pi.GetValue(o, null);
        }
        catch { return null; }
    }

    static string Describe(object o)
    {
        return string.Format("{0} name={1} text={2} visible={3} enabled={4}{5}", o.GetType().Name, Get(o, "Name"),
            Convert.ToString(Get(o, "Text")).Replace("\r", "\\r").Replace("\n", "\\n"), Get(o, "Visible"), Get(o, "Enabled"),
            Get(o, "Tooltip") != null && Convert.ToString(Get(o, "Tooltip")) != "" ? " tooltip=" + Get(o, "Tooltip") : "");
    }

    static readonly string[] ItemProps = { "Items", "SubItems", "Tabs", "DropDownItems" };

    // Toolbar buttons, menu items, tabs: things that aren't controls but have a Text.
    static IEnumerable<object> Items(object o)
    {
        foreach (string prop in ItemProps)
        {
            IEnumerable e = Get(o, prop) as IEnumerable;
            if (e == null || e is string) continue;
            List<object> copy = new List<object>();
            try { foreach (object x in e) if (x != null && !(x is string) && !(x is Control) && x.GetType().GetProperty("Text") != null) copy.Add(x); } catch { }
            foreach (object x in copy) yield return x;
        }
    }

    // The innermost items inside o, in tree order.
    static void Leaves(object o, List<object> list, int budget)
    {
        bool any = false;
        if (budget > 0) foreach (object sub in Items(o)) { any = true; Leaves(sub, list, budget - 1); }
        if (!any && !(o is Control)) list.Add(o);
    }

    static void DumpItem(object item, int depth, StringBuilder sb, string filter, int budget)
    {
        if (filter == "" || Describe(item).IndexOf(filter, StringComparison.OrdinalIgnoreCase) >= 0)
            sb.Append(' ', depth * 2).Append("* ").Append(Describe(item)).Append('\n');
        if (budget <= 0) return;
        foreach (object sub in Items(item)) DumpItem(sub, depth + 1, sb, filter, budget - 1);
    }

    static void DumpControl(Control c, int depth, StringBuilder sb, string filter)
    {
        if (filter == "" || Describe(c).IndexOf(filter, StringComparison.OrdinalIgnoreCase) >= 0)
            sb.Append(' ', depth * 2).Append(Describe(c)).Append(" bounds=").Append(c.Bounds).Append('\n');
        foreach (object item in Items(c)) DumpItem(item, depth + 1, sb, filter, 6);
        foreach (Control k in c.Controls) DumpControl(k, depth + 1, sb, filter);
        if (c.ContextMenuStrip != null) foreach (object item in Items(c.ContextMenuStrip)) DumpItem(item, depth + 1, sb, filter, 6);
    }

    static string Clean(object s) { return Convert.ToString(s).Replace("&", "").Trim(); }

    static object FindIn(object o, string want, bool byName, int budget)
    {
        if (byName ? Convert.ToString(Get(o, "Name")) == want : string.Equals(Clean(Get(o, "Text")), want, StringComparison.OrdinalIgnoreCase)) return o;
        if (budget <= 0) return null;
        foreach (object item in Items(o)) { object r = FindIn(item, want, byName, budget - 1); if (r != null) return r; }
        Control c = o as Control;
        if (c == null) return null;
        foreach (Control k in c.Controls) { object r = FindIn(k, want, byName, budget - 1); if (r != null) return r; }
        // Right-click menus belong to the control too.
        if (c.ContextMenuStrip != null && !ReferenceEquals(c.ContextMenuStrip, o))
            foreach (object item in Items(c.ContextMenuStrip)) { object r = FindIn(item, want, byName, budget - 1); if (r != null) return r; }
        return null;
    }

    static object FindIn(object root, string want, int budget)
    {
        object r = FindIn(root, want, true, budget);
        return r != null ? r : FindIn(root, want, false, budget);
    }

    // One step of a path inside what the steps before it found: "#N" is the
    // N-th child control, anything else a Name (or Text) anywhere below.
    static object Step(object found, string step)
    {
        if (step.StartsWith("#"))
        {
            Control c = found as Control; int n;
            return c != null && int.TryParse(step.Substring(1), out n) && n >= 0 && n < c.Controls.Count ? c.Controls[n] : null;
        }
        return FindIn(found, step, 40);
    }

    // The one way every command looks up its PATH: "NAME", "OUTER/INNER/...",
    // "#N" steps, and "PATH@EXPR" (see the top of the file). Returns null if
    // the path leads nowhere; a bad EXPR throws, which the caller reports.
    static object Find(string want)
    {
        string[] at = want.Split(new char[] { '@' }, 2);
        string[] steps = at[0].Split('/');
        Form[] forms = Forms();
        object found = null;
        int first = 0;
        if (steps.Length > 1)
        {
            Form[] named = Array.FindAll(forms, delegate(Form f) { return f.Name == steps[0]; });
            if (named.Length > 0) { forms = named; first = 1; }
        }
        // Newest form first, so dialogs win over the main window.
        for (int i = forms.Length - 1; i >= 0 && found == null; i--)
            found = Step(forms[i], steps[first]);
        for (int k = first + 1; k < steps.Length && found != null; k++)
            found = Step(found, steps[k]);
        if (found != null && at.Length > 1) found = Eval(found, at[1]);
        return found;
    }

    static string Click(object target)
    {
        Type t = target.GetType();
        foreach (string name in new string[] { "RaiseClick", "PerformClick" })
        {
            MethodInfo m = t.GetMethod(name, BindingFlags.Public | BindingFlags.Instance, null, Type.EmptyTypes, null);
            if (m != null) { m.Invoke(target, null); return "ok " + name + " on " + Describe(target); }
        }
        Control c = target as Control;
        if (c != null)
        {
            // Control.OnClick is the framework's own "raise the Click event".
            MethodInfo m = typeof(Control).GetMethod("OnClick", BindingFlags.NonPublic | BindingFlags.Instance);
            m.Invoke(c, new object[] { EventArgs.Empty });
            return "ok OnClick on " + Describe(target);
        }
        return "ERROR don't know how to click " + t.FullName;
    }

    // ---- reflection over public members ------------------------------------

    static object Member(object o, string name)
    {
        Type t = o.GetType();
        PropertyInfo p = t.GetProperty(name, BindingFlags.Public | BindingFlags.Instance, null, null, Type.EmptyTypes, null);
        if (p != null) return p.GetValue(o, null);
        FieldInfo f = t.GetField(name, BindingFlags.Public | BindingFlags.Instance);
        if (f != null) return f.GetValue(o);
        throw new Exception("no public member " + name + " on " + t.FullName);
    }

    static object Index(object o, string index)
    {
        int n;
        bool isInt = int.TryParse(index, out n);
        if (isInt && o is IList) return ((IList)o)[n];
        foreach (PropertyInfo p in o.GetType().GetProperties(BindingFlags.Public | BindingFlags.Instance))
        {
            ParameterInfo[] ps = p.GetIndexParameters();
            if (ps.Length != 1) continue;
            if (isInt && ps[0].ParameterType == typeof(int)) return p.GetValue(o, new object[] { n });
            if (!isInt && ps[0].ParameterType == typeof(string)) return p.GetValue(o, new object[] { index });
        }
        if (isInt && o is IEnumerable) { int i = 0; foreach (object x in (IEnumerable)o) if (i++ == n) return x; }
        throw new Exception("can't index " + o.GetType().FullName + " with " + index);
    }

    // EXPR: "Items.Count", "Rows[2].Cells[1].Value", "[3]"; "" or "." is the object itself.
    static object Eval(object o, string expr)
    {
        if (expr == "" || expr == ".") return o;
        foreach (string step in expr.Split('.'))
        {
            if (o == null) throw new Exception("null before " + step);
            string name = step; List<string> idx = new List<string>();
            int b = step.IndexOf('[');
            if (b >= 0)
            {
                name = step.Substring(0, b);
                foreach (string part in step.Substring(b).Split(new char[] { '[', ']' }, StringSplitOptions.RemoveEmptyEntries)) idx.Add(part);
            }
            if (name != "") o = Member(o, name);
            foreach (string i in idx) o = Index(o, i);
        }
        return o;
    }

    // For set and call: the object the last name of EXPR belongs to, and that name.
    static object Owner(object target, string expr, out string name)
    {
        int dot = expr.LastIndexOf('.');
        name = expr.Substring(dot + 1);
        object owner = dot < 0 ? target : Eval(target, expr.Substring(0, dot));
        if (owner == null) throw new Exception("null before " + name);
        return owner;
    }

    static object ConvertTo(string s, Type t)
    {
        if (t == typeof(string) || t == typeof(object)) return s;
        if (t.IsEnum) return Enum.Parse(t, s, true);
        if (t == typeof(Point)) { string[] p = s.Split(','); return new Point(int.Parse(p[0]), int.Parse(p[1])); }
        if (t == typeof(Size)) { string[] p = s.Split(','); return new Size(int.Parse(p[0]), int.Parse(p[1])); }
        return Convert.ChangeType(s, t, System.Globalization.CultureInfo.InvariantCulture);
    }

    // A value on one line.
    static string Show(object v)
    {
        if (v == null) return "null";
        string s;
        try { s = Convert.ToString(v); } catch (Exception e) { s = "<" + e.GetType().Name + ">"; }
        s = s.Replace("\r", "\\r").Replace("\n", "\\n");
        if (s.Length > 300) s = s.Substring(0, 300) + "...";
        if (!(v is string) && v is ICollection) s += " (Count=" + ((ICollection)v).Count + ")";
        return s;
    }

    // A value for "get": a collection item by item, anything else on one line with its type.
    static string Listing(object v)
    {
        if (v == null || v is string || !(v is IEnumerable)) return Show(v) + (v != null ? "   <" + v.GetType().FullName + ">" : "");
        StringBuilder sb = new StringBuilder();
        int i = 0;
        foreach (object x in (IEnumerable)v) { sb.Append(i++).Append(": ").Append(Brief(x)).Append('\n'); if (i >= 400) break; }
        return sb.Length == 0 ? "(empty)   <" + v.GetType().FullName + ">" : sb.ToString();
    }

    // One line for an object: its text, or its public properties and fields
    // when its text is only the type name.
    static string Brief(object x)
    {
        if (x == null) return "null";
        Type t = x.GetType();
        if (t.IsPrimitive || x is string || t.IsEnum || Convert.ToString(x) != t.FullName) return Show(x) + "   <" + t.Name + ">";
        StringBuilder sb = new StringBuilder("<" + t.Name + ">");
        foreach (PropertyInfo p in t.GetProperties(BindingFlags.Public | BindingFlags.Instance))
        {
            if (p.GetIndexParameters().Length > 0 || !p.CanRead) continue;
            string v; try { v = Show(p.GetValue(x, null)); } catch { v = "<error>"; }
            sb.Append(' ').Append(p.Name).Append('=').Append(v).Append(';');
        }
        foreach (FieldInfo f in t.GetFields(BindingFlags.Public | BindingFlags.Instance))
        {
            string v; try { v = Show(f.GetValue(x)); } catch { v = "<error>"; }
            sb.Append(' ').Append(f.Name).Append('=').Append(v).Append(';');
        }
        return sb.ToString();
    }

    // Public properties, fields, methods and events of an object, one per
    // line. The framework's and the UI toolkit's own members (namespaces
    // System*, DevComponents*) are left out unless the filter starts with +.
    static string Members(object o, string filter)
    {
        bool all = filter.StartsWith("+");
        if (all) filter = filter.Substring(1);
        StringBuilder sb = new StringBuilder();
        Type t = o.GetType();
        sb.Append("type ");
        for (Type b = t; b != null; b = b.BaseType) sb.Append(b.FullName).Append(b.BaseType != null ? " : " : "\n");
        foreach (MemberInfo m in t.GetMembers(BindingFlags.Public | BindingFlags.Instance))
        {
            string owner = m.DeclaringType.Namespace ?? "";
            if (!all && (owner.StartsWith("System") || owner.StartsWith("DevComponents"))) continue;
            string line;
            if (m is PropertyInfo)
            {
                PropertyInfo p = (PropertyInfo)m;
                string v = "";
                if (p.GetIndexParameters().Length == 0 && p.CanRead) { try { v = " = " + Show(p.GetValue(o, null)); } catch (Exception e) { v = " = <" + e.GetType().Name + ">"; } }
                line = "prop  " + p.PropertyType.Name + " " + p.Name + (p.GetIndexParameters().Length > 0 ? "[]" : "") + (p.CanWrite ? "" : " (ro)") + v;
            }
            else if (m is FieldInfo)
            {
                FieldInfo f = (FieldInfo)m;
                string v; try { v = Show(f.GetValue(o)); } catch (Exception e) { v = "<" + e.GetType().Name + ">"; }
                line = "field " + f.FieldType.Name + " " + f.Name + " = " + v;
            }
            else if (m is MethodInfo)
            {
                MethodInfo mi = (MethodInfo)m;
                if (mi.IsSpecialName) continue;
                StringBuilder ps = new StringBuilder();
                foreach (ParameterInfo pi in mi.GetParameters()) ps.Append(ps.Length > 0 ? ", " : "").Append(pi.ParameterType.Name).Append(' ').Append(pi.Name);
                line = "meth  " + mi.ReturnType.Name + " " + mi.Name + "(" + ps + ")";
            }
            else if (m is EventInfo) line = "event " + ((EventInfo)m).EventHandlerType.Name + " " + m.Name;
            else continue;
            line += "   [" + m.DeclaringType.Name + "]";
            if (filter == "" || line.IndexOf(filter, StringComparison.OrdinalIgnoreCase) >= 0) sb.Append(line).Append('\n');
        }
        return sb.ToString();
    }
}
