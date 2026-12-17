#define main existing_bytecode_test_main
#define vfs_read_file preview_stub_read_file
#define vfs_read_file_segment preview_stub_read_file_segment
#define vfs_write_file preview_stub_write_file
#define vfs_replace_file preview_stub_replace_file
#include "bytecode_preview_test.c"
#undef main
#undef vfs_read_file
#undef vfs_read_file_segment
#undef vfs_write_file
#undef vfs_replace_file

#include "apps/prismcc_runtime.h"
#include "apps/ide_model.h"

static const char* oop_source;

int vfs_read_file(const char* path, char* out, uint32_t capacity, uint32_t* length) {
    const char* source = strcmp(path, "/DATA/DEMO/MAIN.C") == 0 ? oop_source :
        strcmp(path, "/DATA/DEMO/" IDE_GUI_LAYOUT) == 0 ? ide_gui_layout :
        strcmp(path, "/DATA/DEMO/" IDE_GUI_LIBRARY) == 0 ? ide_gui_library : 0;
    if (source == 0 || strlen(source) >= capacity) return -1;
    *length = (uint32_t)strlen(source);
    memcpy(out, source, *length + 1U);
    return 0;
}

int vfs_read_file_segment(const char* path, uint32_t offset, char* out, uint32_t capacity,
    uint32_t* length, uint32_t* total) {
    if (offset != 0U || vfs_read_file(path, out, capacity, length) != 0) return -1;
    *total = *length;
    return 0;
}

int vfs_normalize_path(const char* cwd, const char* input, char* out, uint32_t capacity) {
    return snprintf(out, capacity, "%s%s%s", cwd,
        cwd[strlen(cwd) - 1U] == '/' ? "" : "/", input) < (int)capacity ? 0 : -1;
}

int vfs_write_file(const char* path, const char* data, uint32_t length, int append) {
    (void)path; (void)data; (void)length; (void)append;
    return -1;
}

int vfs_replace_file(const char* path, const char* data, uint32_t length, int overwrite) {
    (void)path; (void)data; (void)length; (void)overwrite;
    return -1;
}

static const uint8_t* compile_oop(const char* source, int gui, uint32_t* length) {
    const uint8_t* compiled = 0;
    char error[128];
    PrismCCDiagnostic diagnostic;
    oop_source = source;
    int status = prismcc_compile_preview("/DATA/DEMO", "/DATA/DEMO/MAIN.C",
        gui ? PRISM_APPLICATION_API : 0U, gui, &compiled, length, error, sizeof(error), &diagnostic);
    if (status != PRISMCC_PROJECT_OK) fprintf(stderr, "compile failed: %s (%u:%u): %.400s\n",
        error, diagnostic.line, diagnostic.column, source);
    assert(status == PRISMCC_PROJECT_OK);
    return compiled;
}

static void expect_result(const char* source, int result) {
    uint32_t length;
    const uint8_t* compiled = compile_oop(source, 0, &length);
    BcvmPreview value = {0};
    for (uint32_t i = 0U; i < 100U && value.state == BCVM_PREVIEW_RUNNING; i++)
        bytecode_vm_preview_slice(compiled, length, &value, 0, i != 0U);
    if (value.state != BCVM_PREVIEW_EXITED || value.exit_code != result)
        fprintf(stderr, "execution state %u, exit %d (expected %d)\n", value.state, value.exit_code, result);
    assert(value.state == BCVM_PREVIEW_EXITED && value.exit_code == result);
}

static void expect_error(const char* source, const char* message) {
    const uint8_t* compiled;
    uint32_t length;
    char error[128];
    PrismCCDiagnostic diagnostic;
    oop_source = source;
    assert(prismcc_compile_preview("/DATA/DEMO", "/DATA/DEMO/MAIN.C", 0U, 0,
        &compiled, &length, error, sizeof(error), &diagnostic) != PRISMCC_PROJECT_OK);
    if (strstr(error, message) == 0) fprintf(stderr, "unexpected error: %s\n", error);
    assert(strstr(error, message) != 0);
}

static void expect_fault(const char* source) {
    uint32_t length;
    const uint8_t* compiled = compile_oop(source, 0, &length);
    BcvmPreview value = {0};
    for (uint32_t i = 0U; i < 100U && value.state == BCVM_PREVIEW_RUNNING; i++)
        bytecode_vm_preview_slice(compiled, length, &value, 0, i != 0U);
    assert(value.state == BCVM_PREVIEW_FAULT);
}

static void gui_class(void) {
    uint32_t length;
    const uint8_t* compiled = compile_oop(
        "class LabelView { private int id;"
        " public LabelView(int n) { this.id = n; }"
        " public void Build() { gui_label(this.id, \"Hello\"); } }"
        "int main() { LabelView v = new LabelView(7); v.Build(); return 4; }", 1, &length);
    ApplicationGui gui = {0};
    bytecode_vm_gui_slice(0U, compiled, length, 0, &gui, 0);
    assert(gui.state == BCVM_PREVIEW_EXITED && gui.exit_code == 4);
    assert(gui.scene.count == 1U && !strcmp(application_gui_text(&gui, 7), "Hello"));

    compiled = compile_oop(
        "class Counter { private int n; public void Build() {"
        " gui_button(1, \"Add\"); gui_label(2, \"Ready\"); }"
        " public void Add() { int i = 0; while (i < 150) {"
        " Counter temporary = new Counter(); i = i + 1; }"
        " this.n = this.n + 1; if (this.n == 2) { gui_set_text(2, \"Updated\"); } }"
        " public int Value() { return this.n; } }"
        "int main() { Counter c = new Counter(); c.Build();"
        " while (c.Value() < 3) { gui_wait(); c.Add(); } return c.Value(); }", 1, &length);
    gui = (ApplicationGui){0};
    bytecode_vm_gui_slice(0U, compiled, length, 0, &gui, 0);
    assert(gui.waiting);
    const GuiEvent click = {GUI_EVENT_CLICK, 1U, 0, 0, 0U};
    for (uint32_t event = 0U; event < 3U; event++) {
        assert(application_gui_event(&gui, &click) == 0);
        for (uint32_t slice = 0U; slice < 100U; slice++) {
            bytecode_vm_gui_slice(0U, compiled, length, 0, &gui, 1);
            if (gui.waiting || gui.state != BCVM_PREVIEW_RUNNING) break;
        }
        assert(gui.state == BCVM_PREVIEW_RUNNING || gui.state == BCVM_PREVIEW_EXITED);
        if (event == 1U) assert(!strcmp(application_gui_text(&gui, 2), "Updated"));
    }
    assert(gui.state == BCVM_PREVIEW_EXITED && gui.exit_code == 3);

    compiled = compile_oop(
        "interface IView<T> { void Set(T text); }"
        "class Label<T> : IView<T> { public void Set(T text) { int i = 0;"
        " while (i < 150) { Label<T> tmp = new Label<T>(); i = i + 1; }"
        " gui_set_text(2, text); } }"
        "int main() { gui_button(1, \"Update\"); gui_label(2, \"Ready\");"
        " IView<string> view = new Label<string>();"
        " while (1) { gui_wait(); view.Set(\"Updated\"); } return 0; }", 1, &length);
    gui = (ApplicationGui){0};
    bytecode_vm_gui_slice(0U, compiled, length, 0, &gui, 0);
    assert(gui.waiting);
    for (uint32_t event = 0U; event < 3U; event++) {
        assert(application_gui_event(&gui, &click) == 0);
        for (uint32_t slice = 0U; slice < 100U; slice++) {
            bytecode_vm_gui_slice(0U, compiled, length, 0, &gui, 1);
            if (gui.waiting || gui.state != BCVM_PREVIEW_RUNNING) break;
        }
        assert(gui.waiting && gui.state == BCVM_PREVIEW_RUNNING);
        assert(!strcmp(application_gui_text(&gui, 2), "Updated"));
    }
    bytecode_vm_gui_discard(0U);
    compiled = compile_oop(
        "interface IValue<T> { T Current { get; } }"
        "class Value<T> : IValue<T> { private T value;"
        " public Value(T initial) { this.value = initial; } public T Current { get { return this.value; } } }"
        "class BadgeView { private IValue<string> caption;"
        " public BadgeView(IValue<string> caption) { this.caption = caption; }"
        " public void Build() { gui_button(1, \"Update\"); gui_label(2, this.caption.Current); }"
        " public void Update() { gui_set_text(2, \"Button activated.\"); } }"
        "int main() { IValue<string> caption = new Value<string>(\"Ready\");"
        " BadgeView view = new BadgeView(caption); view.Build();"
        " while (1) { int id = gui_wait(); if (id == 1) { view.Update(); } } return 0; }", 1, &length);
    gui = (ApplicationGui){0};
    bytecode_vm_gui_slice(0U, compiled, length, 0, &gui, 0);
    assert(gui.waiting && !strcmp(application_gui_text(&gui, 2), "Ready"));
    assert(application_gui_event(&gui, &click) == 0);
    bytecode_vm_gui_slice(0U, compiled, length, 0, &gui, 1);
    assert(gui.waiting && !strcmp(application_gui_text(&gui, 2), "Button activated."));
    bytecode_vm_gui_discard(0U);

    compiled = compile_oop(
        "class Counter { public static int Count { get; set; } }"
        "int main() { Counter.Count = Counter.Count + 1; gui_button(1, \"Add\");"
        " while (Counter.Count < 3) { gui_wait(); Counter.Count = Counter.Count + 1; }"
        " return Counter.Count; }", 1, &length);
    ApplicationGui first = {0}, second = {0};
    bytecode_vm_gui_slice(0U, compiled, length, 0, &first, 0);
    bytecode_vm_gui_slice(1U, compiled, length, 0, &second, 0);
    assert(first.waiting && second.waiting);
    assert(application_gui_event(&first, &click) == 0);
    bytecode_vm_gui_slice(0U, compiled, length, 0, &first, 1);
    assert(first.waiting);
    assert(application_gui_event(&first, &click) == 0);
    bytecode_vm_gui_slice(0U, compiled, length, 0, &first, 1);
    assert(first.state == BCVM_PREVIEW_EXITED && first.exit_code == 3);
    assert(application_gui_event(&second, &click) == 0);
    bytecode_vm_gui_slice(1U, compiled, length, 0, &second, 1);
    assert(second.waiting);
    assert(application_gui_event(&second, &click) == 0);
    bytecode_vm_gui_slice(1U, compiled, length, 0, &second, 1);
    assert(second.state == BCVM_PREVIEW_EXITED && second.exit_code == 3);
    bytecode_vm_gui_discard(0U);
    bytecode_vm_gui_discard(1U);
}

static void gui_library(void) {
    uint32_t length;
    const uint8_t* compiled = compile_oop(ide_gui_starter, 1, &length);
    ApplicationGui first = {0}, second = {0};
    bytecode_vm_gui_slice(0U, compiled, length, 0, &first, 0);
    bytecode_vm_gui_slice(1U, compiled, length, 0, &second, 0);
    assert(first.waiting && second.waiting && first.scene.count == 5U);
    assert(!strcmp(first.title, "Name Badge"));

    const GuiEvent click = {GUI_EVENT_CLICK, 3U, 0, 0, 0U};
    assert(application_gui_event(&first, &click) == 0);
    bytecode_vm_gui_slice(0U, compiled, length, 0, &first, 1);
    assert(first.waiting && !strcmp(application_gui_text(&first, 4), "Type a name first."));
    assert(!strcmp(application_gui_text(&second, 4), "Badge not set yet."));
    const GuiEvent focus = {GUI_EVENT_CLICK, 2U, 0, 0, 0U};
    assert(application_gui_event(&first, &focus) == 0);
    const GuiEvent a = {GUI_EVENT_KEY, 0U, KEY_EVENT_CHARACTER, 'A', 0U};
    const GuiEvent d = {GUI_EVENT_KEY, 0U, KEY_EVENT_CHARACTER, 'd', 0U};
    const GuiEvent lower_a = {GUI_EVENT_KEY, 0U, KEY_EVENT_CHARACTER, 'a', 0U};
    const GuiEvent enter = {GUI_EVENT_KEY, 0U, KEY_EVENT_ENTER, 0, 0U};
    assert(application_gui_event(&first, &a) == 0);
    assert(application_gui_event(&first, &d) == 0);
    assert(application_gui_event(&first, &lower_a) == 0);
    assert(application_gui_event(&first, &enter) == 0);
    bytecode_vm_gui_slice(0U, compiled, length, 0, &first, 1);
    assert(first.waiting && !strcmp(application_gui_text(&first, 4), "Ada"));
    assert(!strcmp(application_gui_text(&second, 2), ""));
    const GuiEvent close = {GUI_EVENT_CLICK, 5U, 0, 0, 0U};
    assert(application_gui_event(&first, &close) == 0);
    bytecode_vm_gui_slice(0U, compiled, length, 0, &first, 1);
    assert(first.state == BCVM_PREVIEW_EXITED && first.exit_code == 0);
    assert(second.waiting);
    bytecode_vm_gui_discard(1U);

    compiled = compile_oop(
        "#include \"PRISMGUI.H\"\n"
        "class Stub : IGuiControl {"
        " public int Id { get { return 7; } } public string Text { get { return \"stub\"; } }"
        " public int Create() { return -9; } public int SetText(string s) { return -8; } }"
        "class Extended : GuiControl { public Extended() : base(8, \"x\") { }"
        " public override int Create() { return -6; } }"
        "int main() { GuiWindow w = new GuiWindow();"
        " if (w.Add(null) != -2) { return 1; }"
        " if (w.Run(null) != -2) { return 2; }"
        " if (w.SetTitle(\"\") != -2) { return 11; }"
        " IGuiControl missing = new GuiLabel(123, \"x\");"
        " if (missing.Id != 123) { return 13; }"
        " if (missing.SetText(\"x\") != -2) { return 14; }"
        " IGuiControl stub = new Stub(); if (w.Add(stub) != -9) { return 3; }"
        " if (stub.SetText(\"x\") != -8) { return 4; }"
        " if (w.Add(new Extended()) != -6) { return 12; }"
        " IGuiControl label = new GuiLabel(1, \"A\");"
        " if (w.Add(label) != 0) { return 5; }"
        " if (w.Add(new GuiInput(1, \"B\")) != -2) { return 6; }"
        " if (w.Add(new GuiButton(0, \"B\")) != -2) { return 7; }"
        " if (label.SetText(\"B\") != 0) { return 8; }"
        " if (label.SetText(\"\\n\") != -2) { return 15; }"
        " if (string_eq(label.Text, \"B\") != 1) { return 9; }"
        " int i = 2; while (i <= 10) {"
        " if (w.Add(new GuiLabel(i, \"x\")) != 0) { return 10; } i = i + 1; }"
        " return w.Add(new GuiLabel(11, \"full\")); }", 1, &length);
    first = (ApplicationGui){0};
    for (uint32_t slice = 0U; slice < 100U && first.state == BCVM_PREVIEW_RUNNING; slice++)
        bytecode_vm_gui_slice(0U, compiled, length, 0, &first, slice != 0U);
    assert(first.state == BCVM_PREVIEW_EXITED && first.exit_code == -4);
    assert(first.scene.count == 10U && !strcmp(application_gui_text(&first, 1), "B"));

    compiled = compile_oop(
        "#include \"PRISMGUI.H\"\n"
        "class Handler : IGuiEventHandler { public int OnActivate(int id) { return -7; } }"
        "int main() { GuiWindow w = new GuiWindow();"
        " int status = w.Add(new GuiButton(1, \"Go\"));"
        " if (status != 0) { return status; } return w.Run(new Handler()); }", 1, &length);
    first = (ApplicationGui){0};
    bytecode_vm_gui_slice(0U, compiled, length, 0, &first, 0);
    assert(first.waiting);
    const GuiEvent trigger = {GUI_EVENT_CLICK, 1U, 0, 0, 0U};
    assert(application_gui_event(&first, &trigger) == 0);
    bytecode_vm_gui_slice(0U, compiled, length, 0, &first, 1);
    assert(first.state == BCVM_PREVIEW_EXITED && first.exit_code == -7);

    compiled = compile_oop(
        "#include \"PRISMGUI.H\"\n"
        "class Handler : IGuiEventHandler { private IGuiControl label;"
        " public Handler(IGuiControl label) { this.label = label; }"
        " public int OnActivate(int id) { int i = 0; while (i < 300) {"
        " GuiLabel temporary = new GuiLabel(i + 10, \"temp\"); i = i + 1; }"
        " return this.label.SetText(\"Kept\"); } }"
        "int main() { GuiWindow w = new GuiWindow();"
        " int status = w.Add(new GuiButton(1, \"Go\"));"
        " if (status != 0) { return status; }"
        " status = w.Add(new GuiLabel(2, \"Ready\"));"
        " if (status != 0) { return status; }"
        " return w.Run(new Handler(new GuiLabel(2, \"unused\"))); }", 1, &length);
    first = (ApplicationGui){0};
    bytecode_vm_gui_slice(0U, compiled, length, 0, &first, 0);
    assert(first.waiting);
    assert(application_gui_event(&first, &trigger) == 0);
    for (uint32_t slice = 0U; slice < 100U; slice++) {
        bytecode_vm_gui_slice(0U, compiled, length, 0, &first, 1);
        if (first.waiting || first.state != BCVM_PREVIEW_RUNNING) break;
    }
    assert(first.waiting && !strcmp(application_gui_text(&first, 2), "Kept"));
    bytecode_vm_gui_discard(0U);

    compiled = compile_oop(
        "#include \"PRISMGUI.H\"\n"
        "int main() { IGuiControl c = new GuiLabel(123, \"x\");"
        " return string_len(c.Text); }", 1, &length);
    first = (ApplicationGui){0};
    bytecode_vm_gui_slice(0U, compiled, length, 0, &first, 0);
    assert(first.state == BCVM_PREVIEW_FAULT);

    char documentation[8192];
    FILE* guide = fopen("docs/PRISMGUI.md", "rb");
    assert(guide != 0);
    size_t size = fread(documentation, 1U, sizeof(documentation) - 1U, guide);
    assert(!ferror(guide) && feof(guide) && fclose(guide) == 0);
    documentation[size] = '\0';
    char* example = strstr(documentation, "```c\n");
    assert(example != 0);
    example += 5;
    char* end = strstr(example, "\n```");
    assert(end != 0);
    *end = '\0';
    compiled = compile_oop(example, 1, &length);
    first = (ApplicationGui){0};
    bytecode_vm_gui_slice(0U, compiled, length, 0, &first, 0);
    assert(first.waiting && !strcmp(application_gui_text(&first, 2), "Ready"));
    assert(application_gui_event(&first, &trigger) == 0);
    bytecode_vm_gui_slice(0U, compiled, length, 0, &first, 1);
    assert(first.waiting && !strcmp(application_gui_text(&first, 2), "Updated"));
    const GuiEvent done = {GUI_EVENT_CLICK, 3U, 0, 0, 0U};
    assert(application_gui_event(&first, &done) == 0);
    bytecode_vm_gui_slice(0U, compiled, length, 0, &first, 1);
    assert(first.state == BCVM_PREVIEW_EXITED && first.exit_code == 0);
}

int main(void) {
    expect_result("class Counter { public static int Count; public static void Add(int n)"
        " { Count = Count + n; } public static int Value { get; set; } }"
        "int main() { Counter.Count = 2; Counter.Add(3); Counter.Value = Counter.Count;"
        " return Counter.Value; }", 5);
    expect_result("class Cache<T> { public static T Value { get; set; } }"
        "int main() { Cache<int>.Value = 7; Cache<string>.Value = \"hello\";"
        " return Cache<int>.Value + string_len(Cache<string>.Value); }", 12);
    expect_result("class Box<T> { public T Item { get; set; } }"
        "class Cache { public static Box<int> Current { get; set; } }"
        "int main() { Cache.Current = new Box<int>(); Cache.Current.Item = 9;"
        " return Cache.Current.Item; }", 9);
    expect_result("class Numbers<T> { public static int N; public static int Next()"
        " { N = N + 1; return N; } }"
        "int main() { Numbers<int>.N = 3; return Numbers<int>.Next() + Numbers<string>.Next(); }", 5);
    expect_result("abstract class A { public abstract int X { get; set; } }"
        "class B : A { public override int X { get; set; } }"
        "int main() { A a = new B(); a.X = 8; return a.X; }", 8);
    expect_result("class C { public static int count; public int Value { get; set; } }"
        "C Make() { C.count = C.count + 1; return new C(); }"
        "int main() { Make().Value = 7; int x = Make().Value; return C.count; }", 2);
    expect_result("class C { private static int n; public static int Value {"
        " get { return n; } set { n = value + 1; } } }"
        "int main() { C.Value = 4; return C.Value; }", 5);
    expect_result("class Base { public static int N; } class Child : Base { }"
        "int main() { Child.N = 7; return Base.N; }", 7);
    expect_result("class Node { public int value; }"
        "class Cache { public static Node Root; }"
        "int main() { Cache.Root = new Node(); Cache.Root.value = 19; int i = 0;"
        " while (i < 300) { Node tmp = new Node(); i = i + 1; } return Cache.Root.value; }", 19);
    expect_error("class C { public static int Value; }"
        "int main() { C c = new C(); return c.Value; }", "unknown class field or property");
    expect_error("class C { public int Value; public static int Get() { return Value; } }"
        "int main() { return C.Get(); }", "instance member requires an object");
    expect_error("class C { public int Value { get; set; } }"
        "int main() { C.Value = 2; return 0; }", "instance member requires an object");
    expect_error("interface I { int Value { get; set; } }"
        "class C : I { public static int Value { get; set; } }"
        "int main() { return 0; }", "interface");
    expect_error("class C { public int Value { get; set; } public int Value { get; set; } }"
        "int main() { return 0; }", "duplicate property");
    expect_error("class C { public int Value { get; set { } } }"
        "int main() { return 0; }", "mix automatic");
    expect_error("class C { public static virtual int Value { get; set; } }"
        "int main() { return 0; }", "invalid");
    expect_fault("class C { public int Value { get; set; } }"
        "int main() { C c = null; return c.Value; }");
    expect_result("class Counter { public int Value { get; set; } }"
        "int main() { Counter c = new Counter(); c.Value = 42; return c.Value; }", 42);
    expect_result("class Counter { private int n; public int Value {"
        " get { return this.n + 1; } set { this.n = value * 2; } } }"
        "int main() { Counter c = new Counter(); c.Value = 5; return c.Value; }", 11);
    expect_result("interface IValue<T> { T Value { get; set; } }"
        "class Box<T> : IValue<T> { public T Value { get; set; } }"
        "int main() { IValue<string> b = new Box<string>(); b.Value = \"ok\";"
        " return string_len(b.Value); }", 2);
    expect_result("class A { public virtual int Value { get { return 1; } } }"
        "class B : A { public override int Value { get { return base.Value + 2; } } }"
        "int main() { A x = new B(); return x.Value; }", 3);
    expect_error("class C { public int Value { get; private set; } }"
        "int main() { C c = new C(); c.Value = 1; return 0; }", "not accessible");
    expect_error("class C { public int Value { get; } }"
        "int main() { C c = new C(); c.Value = 1; return 0; }", "no setter");
    expect_error("class C { public int Value { get; set; } }"
        "int main() { C c = new C(); c.Value = \"bad\"; return 0; }", "type mismatch");
    char example[4096];
    FILE* sample = fopen("examples/classes_prismcc.c", "rb");
    assert(sample != 0);
    size_t example_length = fread(example, 1U, sizeof(example) - 1U, sample);
    assert(!ferror(sample) && feof(sample));
    assert(fclose(sample) == 0);
    example[example_length] = '\0';
    expect_result(example, 0);
    expect_result("class Point { int x; int y; };"
        "int main() { class Point p; p.x = 42; return p.x; }", 42);
    expect_result("class Counter { private int value;"
        " public Counter(int n) { this.value = n; }"
        " public void Add(int n) { this.value = this.value + n; }"
        " public int Value() { return this.value; } }"
        "int main() { Counter c = new Counter(4); c.Add(6); return c.Value(); }", 10);
    expect_result("abstract class Shape { protected int scale;"
        " public Shape(int n) { this.scale = n; }"
        " public abstract int Area();"
        " public virtual int Scaled() { return this.Area() + this.scale; } }"
        "class Box : Shape { private int width;"
        " public Box(int n) : base(3) { this.width = n; }"
        " public override int Area() { return this.width * 2; } }"
        "int main() { Shape s = new Box(5); return s.Scaled(); }", 13);
    expect_result("class Node { public Node next; public int value; }"
        "int main() { Node a = new Node(); Node b = a; b.value = 19;"
        " a.next = b; return a.next.value; }", 19);
    expect_result("class Value { public int n; }"
        "Value Make() { Value v = new Value(); v.n = 12; return v; }"
        "int main() { Value v = Make(); return v.n; }", 12);
    expect_result("class N { public int n; }"
        "int main() { N root = new N(); root.n = 77; int i = 0;"
        " while (i < 300) { N item = new N(); i = i + 1; } return root.n; }", 77);
    expect_result("class A { public int n; }"
        "int main() { A a = null; int empty = a == null; return empty; }", 1);
    expect_result("class O { public int F(int n) { return n; }"
        " public string F(string s) { return s; } }"
        "int main() { O x = new O(); string text = x.F(\"yes\");"
        " return string_len(text); }", 3);
    expect_result("class O { public int F() { return 7; } }"
        "int main() { int n = new O().F(); return n; }", 7);
    expect_result("class O { public int n; public int Value() { return this.n; } }"
        "int main() { O items[3]; items[1] = new O(); items[1].n = 31;"
        " return items[1].Value(); }", 31);
    expect_result("class A { protected int n; public A(int x) { this.n = x; }"
        " public virtual int Score() { return this.n; } }"
        "class B : A { public B() : base(10) { }"
        " public override int Score() { return base.Score() + 1; } }"
        "class C : B { public override int Score() { return base.Score() + 2; } }"
        "int Read(A x) { return x.Score(); }"
        "int main() { A x = (new C()); return Read(x); }", 13);
    expect_result("class V { public int n; }"
        "int main() { V x = Make(); return x.n; }"
        "V Make() { V x = new V(); x.n = 11; return x; }", 11);
    expect_result("class V { public int n; public void Set(int x) { this.n = x; }"
        " public int Get() { return this.n; } }"
        "int main() { Make().Set(3); Make().n = 4; new V().Set(3);"
        " new V().n = 4; new V(); return Make().Get(); }"
        "V Make() { V x = new V(); x.n = 9; return x; }", 9);
    expect_result("class A { } class B : A { } class C : B { }"
        "class Pick { public int F(A x) { return 1; } public int F(B x) { return 2; } }"
        "int G(A x) { return 1; } int G(B x) { return 2; }"
        "int main() { Pick p = new Pick(); C c = new C();"
        " return p.F(c) + p.F(null) + G(c) + G(null); }", 8);
    expect_result("class Inner { public string Text() { return \"ok\"; } }"
        "class Outer { private Inner child; public Outer() { this.child = new Inner(); }"
        " public string Text() { return child.Text(); } }"
        "int main() { Outer x = new Outer(); return string_len(x.Text()); }", 2);
    expect_result("class A { protected int n; } class B : A {"
        " public int Read(B x) { x.n = 6; return x.n; } }"
        "int main() { B b = new B(); return b.Read(b); }", 6);
    expect_result("string Many(int a, int b, int c, int d, int e, int f, int g, int h,"
        " int i, int j, int k, int l, int m, int n, int o, int p, int q) { return \"ok\"; }"
        "int main() { string s = Many(1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1);"
        " return string_len(s); }", 2);
    expect_result("interface IMeasure { int Measure(); }"
        "interface IWidget : IMeasure { int Draw(int x); }"
        "interface IFocus { int Focus(); }"
        "class Widget : IWidget, IFocus { public int Measure() { return 3; }"
        " public virtual int Draw(int x) { return x; } public int Focus() { return 4; } }"
        "class Button : Widget { public override int Draw(int x) { return x + 5; } }"
        "int Paint(IWidget w) { return w.Draw(w.Measure()); }"
        "int main() { IWidget w = new Button(); IMeasure m = w; IFocus f = new Widget();"
        " return Paint(w) + m.Measure() + f.Focus(); }", 15);
    expect_result("interface IValue { int Get(); }"
        "abstract class A : IValue { } class B : A { public int Get() { return 8; } }"
        "class Holder { public IValue item; }"
        "int main() { Holder h = new Holder(); h.item = new B(); return h.item.Get(); }", 8);
    expect_result("class Box<T> { private T item; public Box(T v) { this.item = v; }"
        " public T Get() { return this.item; } }"
        "int main() { Box<int> n = new Box<int>(9); Box<string> s = new Box<string>(\"ok\");"
        " return n.Get() + string_len(s.Get()); }", 11);
    expect_result("interface IValue<T> { T Get(); }"
        "class Box<T> : IValue<T> { private T item; public Box(T v) { this.item = v; }"
        " public T Get() { return this.item; } }"
        "int Read(IValue<int> value) { return value.Get(); }"
        "int main() { IValue<int> v = new Box<int>(12); return Read(v); }", 12);
    expect_result("class Box<T> { private T item; public Box(T v) { this.item = v; }"
        " public T Get() { return this.item; } }"
        "int main() { Box<Box<int>> outer = new Box<Box<int>>(new Box<int>(5));"
        " return outer.Get().Get(); }", 5);
    expect_result("class Pair<T, U> { private T first; private U second;"
        " public Pair(T x, U y) { this.first = x; this.second = y; }"
        " public T First() { T result = this.first; return result; }"
        " public U Second() { return this.second; } }"
        "int main() { Pair<int, string> p = new Pair<int, string>(7, \"ok\");"
        " return p.First() + string_len(p.Second()); }", 9);
    expect_result("class Node<T> { public T value; public Node<T> next; }"
        "class Number { public int value; }"
        "int main() { Node<Number> n = new Node<Number>(); n.next = new Node<Number>();"
        " n.next.value = new Number(); n.next.value.value = 13; return n.next.value.value; }", 13);
    expect_result("interface IValue<T> { T Get(); }"
        "class Base<T> : IValue<T> { protected T value; public Base(T x) { this.value = x; }"
        " public virtual T Get() { return this.value; } }"
        "class Derived : Base<int> { public Derived() : base(4) { }"
        " public override int Get() { return base.Get() + 3; } }"
        "int main() { IValue<int> v = new Derived(); return v.Get(); }", 7);
    expect_result("class Box<T> { private T item; public Box(T v) { this.item = v; }"
        " public T Get() { return this.item; } }"
        "int main() { Box<int> items[2]; items[1] = new Box<int>(17); return items[1].Get(); }", 17);
    expect_result("interface IWidget { int Draw(); } class Button : IWidget {"
        " public int Draw() { return 23; } }"
        "class Panel<T> where T : IWidget { private T child; public Panel(T x) { this.child = x; }"
        " public int Draw() { return this.child.Draw(); } }"
        "int main() { Panel<Button> p = new Panel<Button>(new Button()); return p.Draw(); }", 23);
    expect_result("class Button { public int Get() { return 6; } }"
        "class Factory<T> where T : class, new() { public T Make() { return new T(); } }"
        "int main() { Factory<Button> f = new Factory<Button>(); return f.Make().Get(); }", 6);
    expect_result("class Factory<T> where T : new() { public T Make() { return new T(); } }"
        "int main() { Factory<int> f = new Factory<int>(); return f.Make(); }", 0);
    expect_result("interface IA { int A(); } interface IB { int B(); }"
        "interface IBoth : IA, IB { } class C : IBoth {"
        " public int A() { return 3; } public int B() { return 4; } }"
        "int Which(IA x) { return 1; } int Which(IBoth x) { return x.A() + x.B(); }"
        "int main() { IBoth x = new C(); IA a = x; return Which(x) + a.A(); }", 10);
    expect_result("class Box<T> { public T value; }"
        "class Reader { public int Read(Box<int> box) { return box.value; } }"
        "int main() { Box<int> b = new Box<int>(); b.value = 19;"
        " Reader r = new Reader(); return r.Read(b); }", 19);
    expect_result("class Box<T> { } int main() { int Box = 2; Box = Box + 1; return Box; }", 3);
    expect_error("class C { private int value; } int main() { C c = new C(); return c.value; }",
        "not accessible");
    expect_error("class A { protected int n; } class B : A {"
        " public int Read(A x) { return x.n; } } int main() { return 0; }", "protected");
    expect_error("class A { protected A() { } } class B : A {"
        " public A Make() { return new A(); } } int main() { return 0; }", "not accessible");
    expect_error("abstract class A { public abstract int F(); }"
        "class B : A { } int main() { return 0; }", "abstract");
    expect_error("class A { public int F() { return 1; } }"
        "class B : A { public override int F() { return 2; } }"
        "int main() { return 0; }", "override");
    expect_error("class A { public virtual int F() { return 1; } }"
        "class B : A { private override int F() { return 2; } }"
        "int main() { return 0; }", "override");
    expect_error("class A { } class B : A { }"
        "int main() { B x = new A(); return 0; }", "type mismatch");
    expect_error("class A { } int main() { A x = new A(); return x + 1; }", "arithmetic");
    expect_error("class A { } class B : A { } class P {"
        " public int F(A x, B y) { return 1; } public int F(B x, A y) { return 2; } }"
        "int main() { P p = new P(); B b = new B(); return p.F(b, b); }", "ambiguous");
    expect_error("interface I { int Get(); } class C : I { }"
        "int main() { return 0; }", "interface");
    expect_error("interface I { int Get(); } class C : I { private int Get() { return 1; } }"
        "int main() { return 0; }", "interface");
    expect_error("interface I { int Get(); } class C : I { public string Get() { return \"x\"; } }"
        "int main() { return 0; }", "interface");
    expect_error("interface I { int Get(); } int main() { I value = new I(); return 0; }", "abstract");
    expect_error("interface I { int Get(); } class C { }"
        "int main() { I value = new C(); return 0; }", "type mismatch");
    expect_error("class Box<T> { public T Get(T x) { return x; } }"
        "int main() { Box<int> n = new Box<int>(); return n.Get(\"x\"); }", "matching");
    expect_error("class Box<T> { } int main() { Box<int> n = new Box<string>(); return 0; }", "type mismatch");
    expect_error("class Box<T> { } int main() { Box<int, string> n; return 0; }", "generic");
    expect_error("interface I<T> { T Get(); } class Box<T> : I<T> {"
        " public int Get() { return 1; } } int main() { Box<string> x = new Box<string>(); return 0; }",
        "interface");
    expect_error("class Grow<T> { public Grow<Grow<T>> next; }"
        "int main() { Grow<int> x = new Grow<int>(); return 0; }", "nesting");
    expect_error("interface IWidget { int Draw(); } class Plain { }"
        "class Panel<T> where T : IWidget { } int main() { Panel<Plain> p; return 0; }", "constraint");
    expect_error("class NoDefault { public NoDefault(int x) { } }"
        "class Factory<T> where T : new() { } int main() { Factory<NoDefault> f; return 0; }",
        "constraint");
    expect_error("interface IA { int F(); } interface IB { string F(); }"
        "interface IC : IA, IB { } int main() { return 0; }", "conflicting");
    expect_error("class A<T> : B<T> { } class B<T> : A<T> { }"
        "int main() { A<int> value = new A<int>(); return 0; }", "base class");
    expect_fault("interface I<T> { T Get(); } int main() { I<int> value = null; return value.Get(); }");
    expect_fault("interface I { int Get(); } int main() { I value = null; return value.Get(); }");
    expect_fault("class A { public int F() { return 1; } }"
        "int main() { A x = null; return x.F(); }");
    gui_class();
    gui_library();
    puts("prismcc OOP: ok");
    return 0;
}
