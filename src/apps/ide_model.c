#include "apps/ide_model.h"
#include "apps/application_api.h"

#include "prism_gui_source.inc"

const char* const ide_keywords[] = {
    "int", "int8", "int16", "int32", "uint8", "uint16", "uint32", "char",
    "string", "float", "void", "struct", "class", "interface", "where",
    "public", "private", "protected", "virtual", "override", "abstract",
    "static", "new", "this", "base", "null", "get", "set", "return", "if", "else",
    "while", "for", "system", 0
};

const char* const ide_builtins[] = {
    "main", "print", "print_int", "print_char", "print_color", "read_text", "print_input",
    "input_int", "input_len", "input_eq", "string_len", "string_eq", "file_read", "file_write",
    "file_append", "file_exists", "set_fullscreen", "app_should_quit", "read_key", "app_read_key",
    "app_wait_key_release", "app_exit", "draw_pixel", "driver_service_call", "driver_service_find",
    "driver_serial_write", "driver_serial_read", "driver_io_read8", "driver_io_write8",
    "driver_mmio_read32", "driver_mmio_write32", "driver_pci_find", "driver_pci_read_config32",
    "driver_pci_read_bar32", "driver_pci_claim", "driver_pci_enable", "driver_pci_disable",
    "driver_pci_claim_io_bar", "driver_pci_claim_mmio_bar", "driver_pci_io_read",
    "driver_pci_io_write", "driver_pci_mmio_read32", "driver_pci_mmio_write32",
    "driver_dma_alloc", "driver_dma_alloc_below", "driver_dma_phys", "driver_dma_read",
    "driver_dma_write", "driver_dma_free", "driver_should_stop", "driver_state_read",
    "driver_state_write", "driver_pci_subscribe_irq", "driver_irq_read", "driver_irq_dropped",
    "driver_irq_ack",
#define IDE_BUILTIN_NAME(id, name, arity, arguments, result) #name,
    PRISM_APPLICATION_CALLS(IDE_BUILTIN_NAME)
    PRISM_GUI_CALLS(IDE_BUILTIN_NAME)
#undef IDE_BUILTIN_NAME
    0
};

const char ide_application_starter[] =
    "// PrismOS Application API v1 (text application)\n"
    "int main() {\n"
    "    app_write(\"Your name: \");\n"
    "    string name = read_text();\n"
    "    if (string_len(name) == 0) {\n"
    "        app_write(\"No name entered.\\n\");\n"
    "        return 1;\n"
    "    }\n"
    "    app_write(\"Hello, \");\n"
    "    app_write(name);\n"
    "    app_write(\"!\\n\");\n"
    "    return 0;\n"
    "}\n";

const char ide_gui_layout[] =
    "#include \"" IDE_GUI_LIBRARY "\"\n"
    "\n"
    "// Controls are stacked in the order they are added.\n"
    "class BadgeView : IGuiEventHandler {\n"
    "    private IGuiControl name;\n"
    "    private IGuiControl badge;\n"
    "\n"
    "    public BadgeView(IGuiControl name, IGuiControl badge) {\n"
    "        this.name = name;\n"
    "        this.badge = badge;\n"
    "    }\n"
    "\n"
    "    public int Build(GuiWindow window) {\n"
    "        int result = window.SetTitle(\"Name Badge\");\n"
    "        if (result != 0) { return result; }\n"
    "        result = window.Add(new GuiLabel(1, \"Enter a name for your badge:\"));\n"
    "        if (result != 0) { return result; }\n"
    "        result = window.Add(this.name);\n"
    "        if (result != 0) { return result; }\n"
    "        result = window.Add(new GuiButton(3, \"Make badge\"));\n"
    "        if (result != 0) { return result; }\n"
    "        result = window.Add(this.badge);\n"
    "        if (result != 0) { return result; }\n"
    "        return window.Add(new GuiButton(5, \"Close\"));\n"
    "    }\n"
    "\n"
    "    public int OnActivate(int id) {\n"
    "        if (id == 5) { return 1; }\n"
    "        if (id == 2) { id = 3; }\n"
    "        if (id == 3) {\n"
    "            string text = this.name.Text;\n"
    "            if (string_len(text) == 0) {\n"
    "                return this.badge.SetText(\"Type a name first.\");\n"
    "            }\n"
    "            return this.badge.SetText(text);\n"
    "        }\n"
    "        return 0;\n"
    "    }\n"
    "}\n";

const char ide_gui_starter[] =
    "#include \"" IDE_GUI_LAYOUT "\"\n"
    "\n"
    "int main() {\n"
    "    GuiWindow window = new GuiWindow();\n"
    "    IGuiControl name = new GuiInput(2, \"\");\n"
    "    IGuiControl badge = new GuiLabel(4, \"Badge not set yet.\");\n"
    "    BadgeView view = new BadgeView(name, badge);\n"
    "    int result = view.Build(window);\n"
    "    if (result != 0) { return result; }\n"
    "    result = window.Run(view);\n"
    "    if (result == 1) { return 0; }\n"
    "    return result;\n"
    "}\n";

uint32_t ide_length(const char* text) {
    uint32_t n = 0U;
    while (text[n] != '\0') n++;
    return n;
}

int ide_equal(const char* a, const char* b) {
    while (*a != '\0' && *a == *b) { a++; b++; }
    return *a == *b;
}

void ide_upper(char* text) {
    for (; *text != '\0'; text++)
        if (*text >= 'a' && *text <= 'z') *text -= 'a' - 'A';
}

static int digit(char c) { return c >= '0' && c <= '9'; }

static int name_char(char c) {
    return (c >= 'A' && c <= 'Z') || digit(c) || c == '_' || c == '-';
}

int ide_name(const char* name, int folder) {
    uint32_t base = 0U, ext = 0U;
    while (name_char(name[base]) && base < 8U) base++;
    if (base == 0U) return 0;
    if (name[base] == '\0') return 1;
    if (folder || name[base] != '.') return 0;
    const char* suffix = name + base + 1U;
    while (name_char(suffix[ext]) && ext < 3U) ext++;
    return ext != 0U && suffix[ext] == '\0';
}

int ide_source(const char* name) {
    if (!ide_name(name, 0)) return 0;
    uint32_t n = ide_length(name);
    return n >= 3U && name[n - 2U] == '.' && (name[n - 1U] == 'C' || name[n - 1U] == 'H');
}

const char* ide_leaf(const char* path) {
    const char* name = path;
    for (; *path != '\0'; path++) if (*path == '/') name = path + 1;
    return name;
}

int ide_path(const char* path, int root_only) {
    const char* prefix = IDE_PROJECT_BASE;
    uint32_t n = 0U, components = 0U;
    while (prefix[n] != '\0' && prefix[n] == path[n]) n++;
    if (prefix[n] != '\0') return 0;
    for (;;) {
        char name[13];
        uint32_t used = 0U;
        while (n < GUI_PATH_MAX && path[n] != '/' && path[n] != '\0') {
            if (used == 12U) return 0;
            name[used++] = path[n++];
        }
        name[used] = '\0';
        if (n == GUI_PATH_MAX || !ide_name(name, components == 0U)) return 0;
        if (path[n] == '\0') return 1;
        if (root_only || ++components == 15U) return 0;
        n++;
    }
}

int ide_join(char out[GUI_PATH_MAX], const char* parent, const char* name) {
    uint32_t p = ide_length(parent), n;
    if (!ide_name(name, 0)) return 0;
    n = ide_length(name);
    if (p + n + 2U > GUI_PATH_MAX) return 0;
    for (uint32_t i = 0U; i < p; i++) out[i] = parent[i];
    out[p++] = '/';
    for (uint32_t i = 0U; i <= n; i++) out[p + i] = name[i];
    return ide_path(out, 0);
}

static int manifest_value(const char* text, uint32_t size, uint32_t* pos,
    const char* prefix, char* value, uint32_t capacity) {
    uint32_t n = 0U;
    for (; *prefix != '\0'; prefix++) {
        if (*pos >= size || text[(*pos)++] != *prefix) return 0;
    }
    while (*pos < size && text[*pos] != '\n' && text[*pos] != '\r') {
        char c = text[(*pos)++];
        if (c < 32 || c > 126 || n + 1U >= capacity) return 0;
        value[n++] = c;
    }
    value[n] = '\0';
    if (*pos < size && text[*pos] == '\r') {
        (*pos)++;
        if (*pos == size) return 0;
    }
    return *pos == size || text[(*pos)++] == '\n';
}

int ide_manifest_parse(const char* text, uint32_t size, IdeProject* project) {
    IdeProject parsed = {0};
    char version[2], target[12], api[11];
    uint32_t pos = 0U;
    if (size > IDE_MANIFEST_MAX
        || !manifest_value(text, size, &pos, "PRISMIDE ", version, sizeof(version))
        || !ide_equal(version, "1")
        || !manifest_value(text, size, &pos, "NAME=", parsed.name, sizeof(parsed.name))
        || !ide_name(parsed.name, 1)
        || !manifest_value(text, size, &pos, "SOURCE=", parsed.source, sizeof(parsed.source))
        || !ide_source(parsed.source) || parsed.source[ide_length(parsed.source) - 1U] != 'C'
        || !manifest_value(text, size, &pos, "TARGET=", target, sizeof(target)))
        return IDE_MANIFEST_INVALID;
    if (ide_equal(target, "PDR")) parsed.target = IDE_TARGET_PDR;
    else if (ide_equal(target, "APPLICATION") || ide_equal(target, "GUI")) {
        if (!manifest_value(text, size, &pos, "API=", api, sizeof(api))
            || pos != size || api[0] == '\0') return IDE_MANIFEST_INVALID;
        for (uint32_t i = 0U; api[i] != '\0'; i++)
            if (!digit(api[i])) return IDE_MANIFEST_INVALID;
        if (!ide_equal(api, PRISM_APPLICATION_API_TEXT)) return IDE_MANIFEST_UNSUPPORTED_API;
        parsed.target = ide_equal(target, "GUI") ? IDE_TARGET_GUI : IDE_TARGET_APPLICATION;
        parsed.api_version = PRISM_APPLICATION_API;
    } else if (!ide_equal(target, "APP")) return IDE_MANIFEST_INVALID;
    if (pos != size) return IDE_MANIFEST_INVALID;
    *project = parsed;
    return IDE_MANIFEST_OK;
}

uint32_t ide_manifest_format(char out[IDE_MANIFEST_MAX], const IdeProject* project) {
    const char* target;
    switch (project->target) {
        case IDE_TARGET_APP: target = "APP\n"; break;
        case IDE_TARGET_PDR: target = "PDR\n"; break;
        case IDE_TARGET_APPLICATION: target = "APPLICATION\nAPI=" PRISM_APPLICATION_API_TEXT "\n"; break;
        case IDE_TARGET_GUI: target = "GUI\nAPI=" PRISM_APPLICATION_API_TEXT "\n"; break;
        default: return 0U;
    }
    if (project->api_version != (project->target == IDE_TARGET_APPLICATION
        || project->target == IDE_TARGET_GUI ? PRISM_APPLICATION_API : 0U))
        return 0U;
    const char* fields[] = {"PRISMIDE 1\nNAME=", project->name, "\nSOURCE=", project->source,
        "\nTARGET=", target};
    uint32_t n = 0U;
    for (uint32_t i = 0U; i < sizeof(fields) / sizeof(fields[0]); i++) {
        for (const char* p = fields[i]; *p != '\0'; p++) {
            if (n + 1U >= IDE_MANIFEST_MAX) return 0U;
            out[n++] = *p;
        }
    }
    out[n] = '\0';
    return n;
}

int ide_recent_parse(const char* data, uint32_t size, char name[9]) {
    uint32_t pos = 0U;
    return size <= sizeof(IDE_RECENT_PREFIX) + 9U
        && manifest_value(data, size, &pos, IDE_RECENT_PREFIX, name, 9U)
        && pos == size && ide_name(name, 1);
}

int ide_text_decode(char* out, const char* raw, uint32_t size, uint32_t* length, int* crlf) {
    uint32_t n = 0U;
    int saw_lf = 0, saw_crlf = 0;
    if (size > IDE_SOURCE_MAX) return IDE_TEXT_TOO_LARGE;
    for (uint32_t i = 0U; i < size; i++) {
        char c = raw[i];
        if (c == '\r') {
            if (i + 1U == size || raw[i + 1U] != '\n') return IDE_TEXT_UNSUPPORTED;
            c = '\n';
            i++;
            saw_crlf = 1;
        } else if (c == '\n') saw_lf = 1;
        else if (c != '\t' && (c < 32 || (unsigned char)c > 126U)) return IDE_TEXT_UNSUPPORTED;
        if (out != 0) out[n] = c;
        n++;
    }
    if (saw_lf && saw_crlf) return IDE_TEXT_MIXED_EOL;
    if (out != 0) out[n] = '\0';
    *length = n;
    *crlf = saw_crlf;
    return IDE_TEXT_OK;
}

static int alpha(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

int ide_ident(char c) { return alpha(c) || digit(c); }

uint32_t ide_token(const char* text, uint32_t available, int* kind) {
    if (available == 0U) return 0U;
    uint32_t n = 1U;
    char c = text[0];
    if (c == '/' && available > 1U && text[1] == '/') {
        *kind = IDE_COMMENT;
        while (n < available && text[n] != '\n') n++;
    } else if (c == '\'' || c == '"') {
        *kind = IDE_STRING;
        while (n < available && text[n] != '\n') {
            char next = text[n++];
            if (next == c) break;
            if (next == '\\' && n < available && text[n] != '\n') n++;
        }
    } else if (c == '#' && available > 1U && alpha(text[1])) {
        *kind = IDE_DIRECTIVE;
        while (n < available && ide_ident(text[n])) n++;
    } else if (alpha(c)) {
        *kind = IDE_IDENTIFIER;
        while (n < available && ide_ident(text[n])) n++;
        for (uint32_t i = 0U; ide_keywords[i] != 0; i++) {
            uint32_t j = 0U;
            while (j < n && ide_keywords[i][j] == text[j]) j++;
            if (j == n && ide_keywords[i][j] == '\0') { *kind = IDE_KEYWORD; break; }
        }
        if (*kind == IDE_IDENTIFIER) {
            for (uint32_t i = 0U; ide_builtins[i] != 0; i++) {
                uint32_t j = 0U;
                while (j < n && ide_builtins[i][j] == text[j]) j++;
                if (j == n && ide_builtins[i][j] == '\0') { *kind = IDE_BUILTIN; break; }
            }
        }
    } else if (digit(c)) {
        *kind = IDE_NUMBER;
        if (c == '0' && available > 2U && (text[1] == 'x' || text[1] == 'X')) {
            n++;
            while (n < available && (digit(text[n]) || (text[n] >= 'A' && text[n] <= 'F')
                || (text[n] >= 'a' && text[n] <= 'f'))) n++;
        } else {
            while (n < available && digit(text[n])) n++;
            if (n + 1U < available && text[n] == '.' && digit(text[n + 1U])) {
                n++;
                while (n < available && digit(text[n])) n++;
            }
        }
    } else *kind = c == '\t' || c == ' ' || c == '\n' ? IDE_SPACE : IDE_OPERATOR;
    return n;
}
