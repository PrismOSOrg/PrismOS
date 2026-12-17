interface IGuiControl {
    int Id { get; }
    string Text { get; }
    int Create();
    int SetText(string text);
}

interface IGuiEventHandler {
    int OnActivate(int id);
}

abstract class GuiControl : IGuiControl {
    private int id;
    protected string initial;

    protected GuiControl(int id, string initial) {
        this.id = id;
        this.initial = initial;
    }

    public int Id { get { return this.id; } }
    public string Text { get { return gui_text(this.id); } }
    public abstract int Create();
    public int SetText(string text) { return gui_set_text(this.id, text); }
}

class GuiLabel : GuiControl {
    public GuiLabel(int id, string text) : base(id, text) { }
    public override int Create() { return gui_label(this.Id, this.initial); }
}

class GuiButton : GuiControl {
    public GuiButton(int id, string text) : base(id, text) { }
    public override int Create() { return gui_button(this.Id, this.initial); }
}

class GuiInput : GuiControl {
    public GuiInput(int id, string text) : base(id, text) { }
    public override int Create() { return gui_input(this.Id, this.initial); }
}

class GuiWindow {
    public int SetTitle(string title) { return gui_title(title); }

    public int Add(IGuiControl control) {
        if (control == null) { return -2; }
        return control.Create();
    }

    public int Run(IGuiEventHandler handler) {
        if (handler == null) { return -2; }
        while (1) {
            int result = handler.OnActivate(gui_wait());
            if (result != 0) { return result; }
        }
        return 0;
    }
}
