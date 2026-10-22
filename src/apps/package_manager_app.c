#include "apps/package_manager.h"
#include "apps/package_manager_config.h"
#include "apps/package_api.h"

#include "display/console.h"
#include "filesystem/vfs.h"
#include "input/keyboard.h"

typedef enum {
    UI_API_VIEW_NONE = 0,
    UI_API_VIEW_ACCOUNT,
    UI_API_VIEW_FAVORITES,
    UI_API_VIEW_RELEASES,
    UI_API_VIEW_PUBLIC_STATS,
    UI_API_VIEW_USER_DOWNLOADS
} UiApiView;

typedef enum {
    UI_API_FORM_NONE = 0,
    UI_API_FORM_AUTH_WARNING,
    UI_API_FORM_LOGIN,
    UI_API_FORM_REGISTER,
    UI_API_FORM_UPLOAD,
    UI_API_FORM_EDIT_DESCRIPTION
} UiApiForm;

typedef struct {
    uint32_t columns;
    uint32_t rows;
    uint32_t selected;
    uint32_t first_visible;
    int details_open;
    int repository_settings_open;
    UiApiView api_view;
    UiApiForm api_form;
    uint8_t repository_field;
    uint8_t api_field;
    uint8_t register_after_warning;
    uint32_t repository_host_length;
    uint32_t repository_port_length;
    uint32_t api_item_count;
    uint32_t api_selected;
    uint32_t api_first_visible;
    char repository_host[254];
    char repository_port[6];
    char account_username[25];
    char account_password[129];
    char upload_path[192];
    char upload_id[33];
    char upload_version[33];
    char upload_description[121];
    char edit_description[121];
    int confirm_remove;
    char status[160];
    char description[121];
    VGA_Color status_color;
} PackageUiState;

static package_api_release_t api_release_entries[PACKAGE_API_MAX_ITEMS];
static package_api_download_stat_t api_stats_entries[PACKAGE_API_MAX_ITEMS];

static void ui_copy(char* destination, uint32_t capacity, const char* source) {
    uint32_t index = 0U;
    if (capacity == 0U) return;
    while (source[index] != '\0' && index + 1U < capacity) {
        destination[index] = source[index];
        index++;
    }
    destination[index] = '\0';
}

static char ui_lower(char character) {
    return character >= 'A' && character <= 'Z'
        ? (char)(character - 'A' + 'a') : character;
}

static uint32_t ui_text_length(const char* text) {
    uint32_t length = 0U;
    while (text[length] != '\0') length++;
    return length;
}

static void ui_write_clipped(const char* text, uint32_t width) {
    for (uint32_t i = 0U; text[i] != '\0' && i < width; i++) console_write_char(text[i]);
}

static void ui_row(const PackageUiState* state, uint32_t row, VGA_Color foreground,
    VGA_Color background, const char* text) {
    console_set_color(foreground, background);
    console_clear_row((int)row);
    console_set_cursor(1, (int)row);
    ui_write_clipped(text, state->columns - 2U);
}

static void ui_set_status(PackageUiState* state, const char* text, VGA_Color color) {
    ui_copy(state->status, sizeof(state->status), text);
    state->status_color = color;
}

static void ui_draw_entry(PackageUiState* state, uint32_t index, uint32_t row) {
    package_manager_entry_t entry;
    char line[160];
    uint32_t length = 0U;
    VGA_Color foreground = index == state->selected ? COLOR_WHITE : COLOR_LIGHT_GRAY;
    VGA_Color background = index == state->selected ? COLOR_BLUE : COLOR_BLACK;
    if (package_manager_get_entry(index, &entry) != 0) return;
    line[0] = '\0';
#define UI_APPEND(text) do { \
    const char* part = (text); \
    while (*part != '\0' && length + 1U < sizeof(line)) line[length++] = *part++; \
    line[length] = '\0'; \
} while (0)
    UI_APPEND(index == state->selected ? "> " : "  ");
    UI_APPEND(entry.favorite ? "* " : "  ");
    UI_APPEND(entry.id); UI_APPEND("  "); UI_APPEND(entry.version); UI_APPEND("  ");
    console_set_color(foreground, background);
    console_clear_row((int)row);
    console_set_cursor(1, (int)row);
    ui_write_clipped(line, state->columns - 2U);
    console_set_color(COLOR_DARK_GRAY, background);
    console_set_cursor((int)(state->columns > 22U ? state->columns - 21U : 1U), (int)row);
    console_write_uint(entry.size);
    console_write(" B  ");
    console_set_color(entry.installed ? COLOR_LIGHT_GREEN : COLOR_YELLOW, background);
    ui_write_clipped(entry.installed ? "INSTALLED" : "AVAILABLE", 9U);
#undef UI_APPEND
}

static void ui_draw_list(PackageUiState* state) {
    uint32_t count = package_manager_count();
    uint32_t list_capacity = state->rows > 8U ? state->rows - 8U : 1U;
    uint32_t end = state->first_visible + list_capacity;
    console_set_cursor_visible(0);
    ui_row(state, 0U, COLOR_WHITE, COLOR_BLUE, " PrismOS   PACKAGE MANAGER");
    ui_row(state, 1U, COLOR_LIGHT_CYAN, COLOR_BLACK,
        " Browse/install  A account  P upload  B remote favorite  C repository");
    ui_row(state, 2U, COLOR_DARK_GRAY, COLOR_BLACK,
        " Configured HTTP repository  |  SHA-256 checks integrity, not publisher identity");
    ui_row(state, 3U, COLOR_LIGHT_CYAN, COLOR_BLACK,
        " SELECT  * favorite   ID / VERSION                                  SIZE       STATUS");
    for (uint32_t line = 0U; line < list_capacity; line++) {
        uint32_t row = 4U + line;
        uint32_t index = state->first_visible + line;
        if (index < count && index < end) ui_draw_entry(state, index, row);
        else { console_clear_row((int)row); }
    }
    ui_row(state, state->rows - 3U, state->status_color, COLOR_BLACK, state->status);
    ui_row(state, state->rows - 2U, COLOR_LIGHT_GRAY, COLOR_BLACK,
        " Up/Down select  Enter info  I install  U remove  F local favorite  R refresh");
    ui_row(state, state->rows - 1U, COLOR_BLACK, COLOR_LIGHT_GRAY,
        " Esc / Q exit                                           PrismOS Package Manager ");
}

static void ui_draw_details(PackageUiState* state) {
    package_manager_entry_t entry;
    if (package_manager_get_entry(state->selected, &entry) != 0) return;
    console_set_cursor_visible(0);
    ui_row(state, 0U, COLOR_WHITE, COLOR_BLUE, " PrismOS   PACKAGE DETAILS");
    ui_row(state, 1U, COLOR_LIGHT_CYAN, COLOR_BLACK, " Metadata is retrieved from the repository manifest");
    ui_row(state, 3U, COLOR_YELLOW, COLOR_BLACK, " PACKAGE");
    console_set_color(COLOR_WHITE, COLOR_BLACK);
    console_set_cursor(2, 4); console_write("ID          "); console_writeln(entry.id);
    console_set_cursor(2, 5); console_write("Version     "); console_writeln(entry.version);
    console_set_cursor(2, 6); console_write("Size        "); console_write_uint(entry.size); console_writeln(" bytes");
    console_set_cursor(2, 7); console_write("State       "); console_writeln(entry.installed ? "Installed" : "Not installed");
    console_set_cursor(2, 8); console_write("Favorite    "); console_writeln(entry.favorite ? "Yes" : "No");
    console_set_cursor(2, 10); console_set_color(COLOR_LIGHT_CYAN, COLOR_BLACK);
    console_writeln("Description");
    console_set_cursor(2, 11); console_set_color(COLOR_LIGHT_GRAY, COLOR_BLACK);
    ui_write_clipped(state->description[0] != '\0' ? state->description : "(no description)", state->columns - 4U);
    console_set_cursor(2, 13); console_set_color(COLOR_DARK_GRAY, COLOR_BLACK);
    console_write("SHA-256: "); ui_write_clipped(entry.sha256, state->columns - 12U);
    ui_row(state, state->rows - 3U, state->status_color, COLOR_BLACK, state->status);
    ui_row(state, state->rows - 2U, COLOR_LIGHT_GRAY, COLOR_BLACK,
        " I install  U remove  F local favorite  B remote favorite  A account");
    ui_row(state, state->rows - 1U, COLOR_BLACK, COLOR_LIGHT_GRAY, " Esc / Enter back");
}

static void ui_draw_repository_settings(const PackageUiState* state) {
    uint32_t box_width = state->columns > 76U ? 72U : state->columns - 4U;
    uint32_t box_height = 10U;
    uint32_t x = (state->columns - box_width) / 2U;
    uint32_t y = (state->rows - box_height) / 2U;
    const char* host_label = "Address: ";
    const char* port_label = "Port:    ";
    for (uint32_t line = 0U; line < box_height; line++) {
        console_set_color(COLOR_LIGHT_GRAY, COLOR_BLUE);
        console_set_cursor((int)x, (int)(y + line));
        for (uint32_t column = 0U; column < box_width; column++) console_write_char(' ');
    }
    console_set_color(COLOR_WHITE, COLOR_BLUE);
    console_set_cursor((int)(x + 2U), (int)(y + 1U));
    console_write("PACKAGE REPOSITORY");
    console_set_color(COLOR_LIGHT_CYAN, COLOR_BLUE);
    console_set_cursor((int)(x + 2U), (int)(y + 2U));
    ui_write_clipped("Enter the server hostname or IPv4 address and HTTP port.",
        box_width - 4U);

    uint32_t host_width = box_width - 4U - ui_text_length(host_label);
    uint32_t host_start = state->repository_host_length > host_width
        ? state->repository_host_length - host_width : 0U;
    console_set_color(state->repository_field == 0U ? COLOR_YELLOW : COLOR_LIGHT_GRAY,
        COLOR_BLUE);
    console_set_cursor((int)(x + 2U), (int)(y + 4U));
    console_write(host_label);
    ui_write_clipped(&state->repository_host[host_start], host_width);
    if (state->repository_field == 0U && state->repository_host_length < host_width)
        console_write_char('_');

    uint32_t port_width = box_width - 4U - ui_text_length(port_label);
    uint32_t port_start = state->repository_port_length > port_width
        ? state->repository_port_length - port_width : 0U;
    console_set_color(state->repository_field == 1U ? COLOR_YELLOW : COLOR_LIGHT_GRAY,
        COLOR_BLUE);
    console_set_cursor((int)(x + 2U), (int)(y + 5U));
    console_write(port_label);
    ui_write_clipped(&state->repository_port[port_start], port_width);
    if (state->repository_field == 1U && state->repository_port_length < port_width)
        console_write_char('_');

    console_set_color(COLOR_LIGHT_GRAY, COLOR_BLUE);
    console_set_cursor((int)(x + 2U), (int)(y + 7U));
    console_write("Up/Down selects a field; Enter moves on or saves.");
    console_set_cursor((int)(x + 2U), (int)(y + 8U));
    console_write("Settings persist on this drive. Esc cancels.");
}

static void ui_format_port(char destination[6], uint16_t port) {
    char reversed[5];
    uint32_t count = 0U;
    do {
        reversed[count++] = (char)('0' + port % 10U);
        port = (uint16_t)(port / 10U);
    } while (port != 0U);
    for (uint32_t i = 0U; i < count; i++) destination[i] = reversed[count - i - 1U];
    destination[count] = '\0';
}

static void ui_open_repository_settings(PackageUiState* state) {
    uint16_t port = 0U;
    int result = package_manager_get_repository(state->repository_host,
        sizeof(state->repository_host), &port);
    if (result != PACKAGE_MANAGER_OK) {
        ui_copy(state->repository_host, sizeof(state->repository_host),
            PACKAGE_MANAGER_REPOSITORY_HOST);
        port = (uint16_t)PACKAGE_MANAGER_REPOSITORY_PORT;
        ui_set_status(state, "Saved settings could not be read; enter values to replace them.",
            COLOR_YELLOW);
    } else {
        ui_set_status(state, "Edit the repository used for catalog and package requests.",
            COLOR_LIGHT_CYAN);
    }
    state->repository_host_length = ui_text_length(state->repository_host);
    ui_format_port(state->repository_port, port);
    state->repository_port_length = ui_text_length(state->repository_port);
    state->repository_field = 0U;
    state->repository_settings_open = 1;
}

static void ui_refresh(PackageUiState* state);

static void ui_save_repository_settings(PackageUiState* state) {
    uint32_t port = 0U;
    if (state->repository_port_length == 0U) {
        ui_set_status(state, "Port must be between 1 and 65535.", COLOR_LIGHT_RED);
        return;
    }
    for (uint32_t i = 0U; i < state->repository_port_length; i++) {
        char digit = state->repository_port[i];
        if (digit < '0' || digit > '9') {
            ui_set_status(state, "Port must be between 1 and 65535.", COLOR_LIGHT_RED);
            return;
        }
        port = port * 10U + (uint32_t)(digit - '0');
        if (port > 65535U) {
            ui_set_status(state, "Port must be between 1 and 65535.", COLOR_LIGHT_RED);
            return;
        }
    }
    if (port == 0U) {
        ui_set_status(state, "Port must be between 1 and 65535.", COLOR_LIGHT_RED);
        return;
    }
    int result = package_manager_set_repository(state->repository_host, (uint16_t)port);
    if (result != PACKAGE_MANAGER_OK) {
        ui_set_status(state, package_manager_error_text(result), COLOR_LIGHT_RED);
        return;
    }
    state->repository_settings_open = 0;
    ui_set_status(state, "Repository saved; changing host clears sign-in. Refreshing ...",
        COLOR_YELLOW);
    ui_refresh(state);
}

static void ui_handle_repository_settings(PackageUiState* state, KeyEvent event) {
    if (event.type == KEY_EVENT_CHARACTER && event.character == 27) {
        state->repository_settings_open = 0;
        ui_set_status(state, "Repository settings unchanged.", COLOR_LIGHT_CYAN);
    } else if (event.type == KEY_EVENT_UP || event.type == KEY_EVENT_DOWN) {
        state->repository_field = state->repository_field == 0U ? 1U : 0U;
    } else if (event.type == KEY_EVENT_ENTER) {
        if (state->repository_field == 0U) state->repository_field = 1U;
        else ui_save_repository_settings(state);
    } else if (event.type == KEY_EVENT_BACKSPACE) {
        if (state->repository_field == 0U && state->repository_host_length != 0U) {
            state->repository_host[--state->repository_host_length] = '\0';
        } else if (state->repository_field == 1U && state->repository_port_length != 0U) {
            state->repository_port[--state->repository_port_length] = '\0';
        }
    } else if (event.type == KEY_EVENT_CHARACTER) {
        char character = event.character;
        if (state->repository_field == 0U && state->repository_host_length < 253U
            && ((character >= 'a' && character <= 'z')
                || (character >= 'A' && character <= 'Z')
                || (character >= '0' && character <= '9')
                || character == '.' || character == '-')) {
            state->repository_host[state->repository_host_length++] = character;
            state->repository_host[state->repository_host_length] = '\0';
        } else if (state->repository_field == 1U && state->repository_port_length < 5U
            && character >= '0' && character <= '9') {
            state->repository_port[state->repository_port_length++] = character;
            state->repository_port[state->repository_port_length] = '\0';
        }
    }
}

static void ui_open_api_form(PackageUiState* state, UiApiForm form) {
    state->api_form = form;
    state->api_field = 0U;
    state->account_username[0] = '\0';
    state->account_password[0] = '\0';
    state->upload_path[0] = '\0';
    state->upload_id[0] = '\0';
    state->upload_version[0] = '\0';
    state->upload_description[0] = '\0';
    state->edit_description[0] = '\0';
}

static int ui_load_api_view(PackageUiState* state, UiApiView view) {
    uint32_t count = 0U;
    int result;
    state->api_item_count = 0U;
    state->api_selected = 0U;
    state->api_first_visible = 0U;
    if (view == UI_API_VIEW_FAVORITES) {
        result = package_api_get_favorites(api_release_entries,
            PACKAGE_API_MAX_ITEMS, &count);
    } else if (view == UI_API_VIEW_RELEASES) {
        result = package_api_get_releases(api_release_entries,
            PACKAGE_API_MAX_ITEMS, &count);
    } else if (view == UI_API_VIEW_PUBLIC_STATS) {
        result = package_api_get_download_stats(api_stats_entries,
            PACKAGE_API_MAX_ITEMS, &count);
    } else if (view == UI_API_VIEW_USER_DOWNLOADS) {
        result = package_api_get_my_downloads(api_stats_entries,
            PACKAGE_API_MAX_ITEMS, &count);
    } else {
        state->api_view = view;
        return PACKAGE_API_OK;
    }
    if (result != PACKAGE_API_OK) {
        ui_set_status(state, package_api_error_text(result), COLOR_LIGHT_RED);
        state->api_view = UI_API_VIEW_ACCOUNT;
        return result;
    }
    state->api_item_count = count;
    state->api_view = view;
    ui_set_status(state, count == 0U ? "No entries were returned."
        : "Repository data loaded.", count == 0U ? COLOR_YELLOW : COLOR_LIGHT_GREEN);
    return PACKAGE_API_OK;
}

static void ui_draw_api_view(const PackageUiState* state) {
    uint32_t box_width = state->columns > 76U ? 72U : state->columns - 4U;
    uint32_t box_height = 14U;
    uint32_t x = (state->columns - box_width) / 2U;
    uint32_t y = (state->rows - box_height) / 2U;
    for (uint32_t line = 0U; line < box_height; line++) {
        console_set_color(COLOR_LIGHT_GRAY, COLOR_BLUE);
        console_set_cursor((int)x, (int)(y + line));
        for (uint32_t column = 0U; column < box_width; column++) console_write_char(' ');
    }
    console_set_color(COLOR_WHITE, COLOR_BLUE);
    console_set_cursor((int)(x + 2U), (int)(y + 1U));
    if (state->api_view == UI_API_VIEW_ACCOUNT) {
        char username[25];
        console_write("PACKAGE REPOSITORY ACCOUNT");
        console_set_color(COLOR_YELLOW, COLOR_BLUE);
        console_set_cursor((int)(x + 2U), (int)(y + 3U));
        ui_write_clipped("WARNING: HTTP is unencrypted; use credentials only on a trusted server.",
            box_width - 4U);
        if (package_api_is_signed_in()
            && package_api_get_username(username, sizeof(username)) == PACKAGE_API_OK) {
            console_set_color(COLOR_LIGHT_GREEN, COLOR_BLUE);
            console_set_cursor((int)(x + 2U), (int)(y + 5U));
            console_write("Signed in as ");
            console_write(username);
            console_set_color(COLOR_LIGHT_GRAY, COLOR_BLUE);
            console_set_cursor((int)(x + 2U), (int)(y + 7U));
            console_write("I verify  V favorites  R releases");
            console_set_cursor((int)(x + 2U), (int)(y + 8U));
            console_write("D downloads  S public stats");
            console_set_cursor((int)(x + 2U), (int)(y + 9U));
            console_write("O sign out  Esc back");
        } else {
            console_set_color(COLOR_LIGHT_GRAY, COLOR_BLUE);
            console_set_cursor((int)(x + 2U), (int)(y + 6U));
            console_write("L sign in   N register   Esc back");
            console_set_cursor((int)(x + 2U), (int)(y + 8U));
            console_write("Credentials and bearer tokens are never saved to disk.");
        }
    } else {
        int show_stats = state->api_view == UI_API_VIEW_PUBLIC_STATS
            || state->api_view == UI_API_VIEW_USER_DOWNLOADS;
        uint32_t list_capacity = show_stats ? (box_height - 7U) / 2U : box_height - 7U;
        if (state->api_view == UI_API_VIEW_FAVORITES) console_write("ACCOUNT FAVORITES");
        else if (state->api_view == UI_API_VIEW_RELEASES) console_write("YOUR RELEASES");
        else if (state->api_view == UI_API_VIEW_PUBLIC_STATS) console_write("PUBLIC DOWNLOAD STATISTICS");
        else console_write("YOUR DOWNLOAD STATISTICS");
        for (uint32_t line = 0U; line < list_capacity; line++) {
            uint32_t index = state->api_first_visible + line;
            uint32_t row = y + 3U + line * (show_stats ? 2U : 1U);
            console_set_color(index == state->api_selected ? COLOR_WHITE : COLOR_LIGHT_GRAY,
                index == state->api_selected ? COLOR_BLUE : COLOR_BLUE);
            console_set_cursor((int)(x + 2U), (int)row);
            for (uint32_t column = 0U; column < box_width - 4U; column++)
                console_write_char(' ');
            console_set_cursor((int)(x + 2U), (int)row);
            if (index >= state->api_item_count) continue;
            console_write(index == state->api_selected ? "> " : "  ");
            if (state->api_view == UI_API_VIEW_FAVORITES
                || state->api_view == UI_API_VIEW_RELEASES) {
                package_api_release_t* entry = &api_release_entries[index];
                ui_write_clipped(entry->id, 20U);
                console_write("  ");
                ui_write_clipped(entry->version, 12U);
                console_write("  ");
                ui_write_clipped(entry->description, box_width - 42U);
            } else {
                package_api_download_stat_t* entry = &api_stats_entries[index];
                ui_write_clipped(entry->id, 17U);
                console_write("/");
                ui_write_clipped(entry->version, 10U);
                console_write(" s:");
                console_write_uint(entry->download_starts);
                console_write(" b:");
                console_write_uint(entry->bytes_served);
                console_set_color(COLOR_DARK_GRAY, COLOR_BLUE);
                console_set_cursor((int)(x + 3U), (int)(row + 1U));
                console_write("last requested: ");
                console_write(entry->last_requested_utc[0] != '\0'
                    ? entry->last_requested_utc : "never");
            }
        }
        console_set_color(COLOR_LIGHT_GRAY, COLOR_BLUE);
        console_set_cursor((int)(x + 2U), (int)(y + box_height - 2U));
        if (state->api_view == UI_API_VIEW_FAVORITES)
            console_write("Up/Down select  D remove favorite  Esc back");
        else if (state->api_view == UI_API_VIEW_RELEASES)
            console_write("Up/Down select  E edit description  Esc back");
        else console_write("Up/Down select  Esc back");
    }
}

static uint32_t ui_api_form_field_count(UiApiForm form) {
    if (form == UI_API_FORM_LOGIN || form == UI_API_FORM_REGISTER) return 2U;
    if (form == UI_API_FORM_UPLOAD) return 4U;
    if (form == UI_API_FORM_EDIT_DESCRIPTION) return 1U;
    return 0U;
}

static void ui_draw_form_value(uint32_t x, uint32_t y, uint32_t width,
    const char* label, const char* value, uint8_t masked, uint8_t focused) {
    uint32_t label_length = ui_text_length(label);
    uint32_t value_width = width > label_length ? width - label_length : 0U;
    uint32_t value_length = ui_text_length(value);
    uint32_t start = value_length > value_width ? value_length - value_width : 0U;
    console_set_color(focused ? COLOR_YELLOW : COLOR_LIGHT_GRAY, COLOR_BLUE);
    console_set_cursor((int)x, (int)y);
    console_write(label);
    for (uint32_t i = start; i < value_length && i - start < value_width; i++)
        console_write_char(masked ? '*' : value[i]);
    if (focused && value_length - start < value_width) console_write_char('_');
}

static void ui_draw_api_form(const PackageUiState* state) {
    uint32_t box_width = state->columns > 76U ? 72U : state->columns - 4U;
    uint32_t box_height = state->api_form == UI_API_FORM_AUTH_WARNING ? 9U : 14U;
    uint32_t x = (state->columns - box_width) / 2U;
    uint32_t y = (state->rows - box_height) / 2U;
    for (uint32_t line = 0U; line < box_height; line++) {
        console_set_color(COLOR_LIGHT_GRAY, COLOR_BLUE);
        console_set_cursor((int)x, (int)(y + line));
        for (uint32_t column = 0U; column < box_width; column++) console_write_char(' ');
    }
    console_set_color(COLOR_WHITE, COLOR_BLUE);
    console_set_cursor((int)(x + 2U), (int)(y + 1U));
    if (state->api_form == UI_API_FORM_AUTH_WARNING) {
        console_write(state->register_after_warning ? "CREATE PACKAGE ACCOUNT" : "SIGN IN TO PACKAGE REPOSITORY");
        console_set_color(COLOR_YELLOW, COLOR_BLUE);
        console_set_cursor((int)(x + 2U), (int)(y + 3U));
        ui_write_clipped("This server uses plain HTTP. Your password is sent without encryption.",
            box_width - 4U);
        console_set_cursor((int)(x + 2U), (int)(y + 4U));
        ui_write_clipped("Continue only on a trusted development network.", box_width - 4U);
        console_set_color(COLOR_LIGHT_GRAY, COLOR_BLUE);
        console_set_cursor((int)(x + 2U), (int)(y + 6U));
        console_write("Y continue    Esc cancel");
        return;
    }

    uint32_t field_count = ui_api_form_field_count(state->api_form);
    if (state->api_form == UI_API_FORM_LOGIN || state->api_form == UI_API_FORM_REGISTER) {
        console_write(state->api_form == UI_API_FORM_LOGIN ? "SIGN IN" : "REGISTER");
        console_set_color(COLOR_YELLOW, COLOR_BLUE);
        console_set_cursor((int)(x + 2U), (int)(y + 2U));
        ui_write_clipped("Passwords and tokens are not stored on disk.", box_width - 4U);
        ui_draw_form_value(x + 2U, y + 5U, box_width - 4U, "Username: ",
            state->account_username, 0U, state->api_field == 0U);
        ui_draw_form_value(x + 2U, y + 6U, box_width - 4U, "Password: ",
            state->account_password, 1U, state->api_field == 1U);
    } else if (state->api_form == UI_API_FORM_UPLOAD) {
        console_write("UPLOAD PRISMOS APPLICATION RELEASE");
        ui_draw_form_value(x + 2U, y + 4U, box_width - 4U, "File path: ",
            state->upload_path, 0U, state->api_field == 0U);
        ui_draw_form_value(x + 2U, y + 5U, box_width - 4U, "Package ID: ",
            state->upload_id, 0U, state->api_field == 1U);
        ui_draw_form_value(x + 2U, y + 6U, box_width - 4U, "Version: ",
            state->upload_version, 0U, state->api_field == 2U);
        ui_draw_form_value(x + 2U, y + 7U, box_width - 4U, "Description: ",
            state->upload_description, 0U, state->api_field == 3U);
    } else {
        console_write("EDIT RELEASE DESCRIPTION");
        ui_draw_form_value(x + 2U, y + 5U, box_width - 4U, "Description: ",
            state->edit_description, 0U, state->api_field == 0U);
    }
    console_set_color(COLOR_LIGHT_GRAY, COLOR_BLUE);
    console_set_cursor((int)(x + 2U), (int)(y + box_height - 2U));
    console_write(field_count > 1U ? "Arrows field  Enter next/save  Backspace delete  Esc"
        : "Enter save  Backspace delete  Esc cancel");
}

static char* ui_api_form_field(PackageUiState* state, uint32_t field,
    uint32_t* out_capacity, uint8_t* out_restricted) {
    *out_restricted = 0U;
    if (state->api_form == UI_API_FORM_LOGIN || state->api_form == UI_API_FORM_REGISTER) {
        if (field == 0U) { *out_capacity = sizeof(state->account_username); *out_restricted = 1U; return state->account_username; }
        *out_capacity = sizeof(state->account_password);
        return state->account_password;
    }
    if (state->api_form == UI_API_FORM_UPLOAD) {
        if (field == 0U) { *out_capacity = sizeof(state->upload_path); return state->upload_path; }
        if (field == 1U) { *out_capacity = sizeof(state->upload_id); *out_restricted = 1U; return state->upload_id; }
        if (field == 2U) { *out_capacity = sizeof(state->upload_version); *out_restricted = 1U; return state->upload_version; }
        *out_capacity = sizeof(state->upload_description); return state->upload_description;
    }
    *out_capacity = sizeof(state->edit_description);
    return state->edit_description;
}

static int ui_package_segment_character(char character) {
    return (character >= 'a' && character <= 'z')
        || (character >= 'A' && character <= 'Z')
        || (character >= '0' && character <= '9')
        || character == '.' || character == '_' || character == '-';
}

static void ui_submit_api_form(PackageUiState* state) {
    int result;
    if (state->api_form == UI_API_FORM_LOGIN || state->api_form == UI_API_FORM_REGISTER) {
        result = state->api_form == UI_API_FORM_LOGIN
            ? package_api_login(state->account_username, state->account_password)
            : package_api_register(state->account_username, state->account_password);
        for (uint32_t i = 0U; i < sizeof(state->account_password); i++)
            state->account_password[i] = '\0';
        if (result == PACKAGE_API_OK) {
            state->api_form = UI_API_FORM_NONE;
            ui_set_status(state, "Signed in for this session; credentials are not persisted.",
                COLOR_LIGHT_GREEN);
        } else {
            ui_set_status(state, package_api_error_text(result), COLOR_LIGHT_RED);
        }
        return;
    }
    if (state->api_form == UI_API_FORM_UPLOAD) {
        char absolute_path[208];
        if (vfs_normalize_path("/", state->upload_path, absolute_path,
                sizeof(absolute_path)) != 0) {
            ui_set_status(state, "Enter a valid absolute or root-relative package path.",
                COLOR_LIGHT_RED);
            return;
        }
        result = package_api_upload(absolute_path, state->upload_id,
            state->upload_version, state->upload_description);
        if (result == PACKAGE_API_OK) {
            state->api_form = UI_API_FORM_NONE;
            ui_set_status(state, "Release uploaded. Refreshing the catalog ...",
                COLOR_LIGHT_GREEN);
            ui_refresh(state);
        } else {
            ui_set_status(state, package_api_error_text(result), COLOR_LIGHT_RED);
        }
        return;
    }
    if (state->api_form == UI_API_FORM_EDIT_DESCRIPTION) {
        package_api_release_t* selected = &api_release_entries[state->api_selected];
        result = package_api_update_release_description(selected->id, selected->version,
            state->edit_description);
        if (result == PACKAGE_API_OK) {
            state->api_form = UI_API_FORM_NONE;
            (void)ui_load_api_view(state, UI_API_VIEW_RELEASES);
        } else {
            ui_set_status(state, package_api_error_text(result), COLOR_LIGHT_RED);
        }
    }
}

static void ui_handle_api_form(PackageUiState* state, KeyEvent event) {
    if (state->api_form == UI_API_FORM_AUTH_WARNING) {
        if (event.type == KEY_EVENT_CHARACTER && event.character == 27) {
            state->api_form = UI_API_FORM_NONE;
        } else if (event.type == KEY_EVENT_CHARACTER && ui_lower(event.character) == 'y') {
            ui_open_api_form(state, state->register_after_warning
                ? UI_API_FORM_REGISTER : UI_API_FORM_LOGIN);
        }
        return;
    }
    if (event.type == KEY_EVENT_CHARACTER && event.character == 27) {
        for (uint32_t i = 0U; i < sizeof(state->account_password); i++)
            state->account_password[i] = '\0';
        state->api_form = UI_API_FORM_NONE;
    } else if ((event.type == KEY_EVENT_UP || event.type == KEY_EVENT_DOWN)
        && ui_api_form_field_count(state->api_form) > 1U) {
        uint32_t count = ui_api_form_field_count(state->api_form);
        state->api_field = (uint8_t)((state->api_field + 1U) % count);
    } else if (event.type == KEY_EVENT_BACKSPACE) {
        uint32_t capacity;
        uint8_t restricted;
        char* value = ui_api_form_field(state, state->api_field, &capacity, &restricted);
        uint32_t length = ui_text_length(value);
        if (length != 0U) value[length - 1U] = '\0';
        (void)capacity;
        (void)restricted;
    } else if (event.type == KEY_EVENT_ENTER) {
        uint32_t count = ui_api_form_field_count(state->api_form);
        if ((uint32_t)state->api_field + 1U < count) state->api_field++;
        else ui_submit_api_form(state);
    } else if (event.type == KEY_EVENT_CHARACTER) {
        uint32_t capacity;
        uint8_t restricted;
        char* value = ui_api_form_field(state, state->api_field, &capacity, &restricted);
        uint32_t length = ui_text_length(value);
        char c = event.character;
        if (length + 1U >= capacity || (uint8_t)c < 32U || (uint8_t)c > 126U) return;
        if (restricted && !ui_package_segment_character(c)) return;
        value[length] = c;
        value[length + 1U] = '\0';
    }
}

static void ui_handle_api_account_view(PackageUiState* state, KeyEvent event) {
    if (event.type == KEY_EVENT_CHARACTER && event.character == 27) {
        state->api_view = UI_API_VIEW_NONE;
        return;
    }
    if (event.type != KEY_EVENT_CHARACTER) return;
    char key = ui_lower(event.character);
    if (!package_api_is_signed_in()) {
        if (key == 'l' || key == 'n') {
            state->register_after_warning = key == 'n';
            state->api_form = UI_API_FORM_AUTH_WARNING;
        }
        return;
    }
    if (key == 'o') {
        int result = package_api_logout();
        ui_set_status(state, result == PACKAGE_API_OK
            ? "Signed out of the package repository." : package_api_error_text(result),
            result == PACKAGE_API_OK ? COLOR_LIGHT_GREEN : COLOR_LIGHT_RED);
    } else if (key == 'i') {
        int result = package_api_validate_session();
        ui_set_status(state, result == PACKAGE_API_OK ? "Account session is valid."
            : package_api_error_text(result), result == PACKAGE_API_OK
            ? COLOR_LIGHT_GREEN : COLOR_LIGHT_RED);
    } else if (key == 'v') (void)ui_load_api_view(state, UI_API_VIEW_FAVORITES);
    else if (key == 'r') (void)ui_load_api_view(state, UI_API_VIEW_RELEASES);
    else if (key == 'd') (void)ui_load_api_view(state, UI_API_VIEW_USER_DOWNLOADS);
    else if (key == 's') (void)ui_load_api_view(state, UI_API_VIEW_PUBLIC_STATS);
}

static void ui_handle_api_list_view(PackageUiState* state, KeyEvent event) {
    uint32_t visible = state->api_view == UI_API_VIEW_PUBLIC_STATS
        || state->api_view == UI_API_VIEW_USER_DOWNLOADS ? 3U : 7U;
    if (event.type == KEY_EVENT_CHARACTER && event.character == 27) {
        state->api_view = UI_API_VIEW_ACCOUNT;
    } else if (event.type == KEY_EVENT_UP && state->api_selected > 0U) {
        state->api_selected--;
    } else if (event.type == KEY_EVENT_DOWN
        && state->api_selected + 1U < state->api_item_count) {
        state->api_selected++;
    } else if (event.type == KEY_EVENT_HOME) {
        state->api_selected = 0U;
    } else if (event.type == KEY_EVENT_END && state->api_item_count != 0U) {
        state->api_selected = state->api_item_count - 1U;
    } else if (state->api_item_count != 0U
        && (event.type == KEY_EVENT_CHARACTER || event.type == KEY_EVENT_BACKSPACE)) {
        char key = ui_lower(event.character);
        if (state->api_view == UI_API_VIEW_FAVORITES
            && (key == 'd' || event.type == KEY_EVENT_BACKSPACE)) {
            package_api_release_t* entry = &api_release_entries[state->api_selected];
            int result = package_api_set_favorite(entry->id, entry->version, 0);
            if (result == PACKAGE_API_OK) (void)ui_load_api_view(state, UI_API_VIEW_FAVORITES);
            else ui_set_status(state, package_api_error_text(result), COLOR_LIGHT_RED);
        } else if (state->api_view == UI_API_VIEW_RELEASES && key == 'e') {
            ui_open_api_form(state, UI_API_FORM_EDIT_DESCRIPTION);
            ui_copy(state->edit_description, sizeof(state->edit_description),
                api_release_entries[state->api_selected].description);
        }
    }
    if (state->api_selected < state->api_first_visible)
        state->api_first_visible = state->api_selected;
    if (state->api_selected >= state->api_first_visible + visible)
        state->api_first_visible = state->api_selected - visible + 1U;
}

static void ui_refresh(PackageUiState* state) {
    ui_set_status(state, "Contacting the repository ...", COLOR_YELLOW);
    ui_draw_list(state);
    int result = package_manager_refresh();
    if (result == PACKAGE_MANAGER_OK) {
        if (state->selected >= package_manager_count()) state->selected = 0U;
        state->first_visible = 0U;
        ui_set_status(state, "Catalog refreshed.", COLOR_LIGHT_GREEN);
    } else {
        ui_set_status(state, package_manager_error_text(result), COLOR_LIGHT_RED);
    }
}

static void ui_show_details(PackageUiState* state) {
    ui_set_status(state, "Loading package manifest ...", COLOR_YELLOW);
    ui_draw_list(state);
    int result = package_manager_get_details(state->selected, state->description,
        sizeof(state->description));
    if (result != PACKAGE_MANAGER_OK) {
        ui_set_status(state, package_manager_error_text(result), COLOR_LIGHT_RED);
        return;
    }
    ui_set_status(state, "Manifest verified.", COLOR_LIGHT_GREEN);
    state->details_open = 1;
}

static void ui_install(PackageUiState* state) {
    ui_set_status(state, "Downloading chunks, checking SHA-256 and app format ...", COLOR_YELLOW);
    ui_draw_list(state);
    int result = package_manager_install(state->selected);
    const char* error_text = result <= PACKAGE_API_ERROR_NETWORK
        && result >= PACKAGE_API_ERROR_AUTH_FAILED
        ? package_api_error_text(result) : package_manager_error_text(result);
    ui_set_status(state, error_text,
        result == PACKAGE_MANAGER_OK ? COLOR_LIGHT_GREEN : COLOR_LIGHT_RED);
}

static void ui_remove(PackageUiState* state) {
    package_manager_entry_t entry;
    if (package_manager_get_entry(state->selected, &entry) != 0 || !entry.installed) {
        ui_set_status(state, "Selected package version is not installed.", COLOR_YELLOW);
        state->confirm_remove = 0;
        return;
    }
    if (state->confirm_remove == 0) {
        state->confirm_remove = 1;
        ui_set_status(state, "Press U again to uninstall the selected package.", COLOR_YELLOW);
        return;
    }
    int result = package_manager_remove(state->selected);
    state->confirm_remove = 0;
    ui_set_status(state, package_manager_error_text(result),
        result == PACKAGE_MANAGER_OK ? COLOR_LIGHT_GREEN : COLOR_LIGHT_RED);
}

static void ui_favorite(PackageUiState* state) {
    int result = package_manager_toggle_favorite(state->selected);
    ui_set_status(state, result == PACKAGE_MANAGER_OK ? "Favorite updated on this drive."
        : package_manager_error_text(result), result == PACKAGE_MANAGER_OK
        ? COLOR_LIGHT_GREEN : COLOR_LIGHT_RED);
}

static void ui_open_account(PackageUiState* state) {
    state->api_view = UI_API_VIEW_ACCOUNT;
    ui_set_status(state, "Account credentials use unencrypted HTTP; trust the configured server.",
        COLOR_YELLOW);
}

static void ui_open_upload(PackageUiState* state) {
    if (!package_api_is_signed_in()) {
        ui_set_status(state, package_api_error_text(PACKAGE_API_ERROR_NOT_AUTHENTICATED),
            COLOR_LIGHT_RED);
        return;
    }
    ui_open_api_form(state, UI_API_FORM_UPLOAD);
}

static void ui_add_remote_favorite(PackageUiState* state) {
    package_manager_entry_t entry;
    if (!package_api_is_signed_in()) {
        ui_set_status(state, package_api_error_text(PACKAGE_API_ERROR_NOT_AUTHENTICATED),
            COLOR_LIGHT_RED);
        return;
    }
    if (package_manager_get_entry(state->selected, &entry) != 0) {
        ui_set_status(state, "Select a package first.", COLOR_YELLOW);
        return;
    }
    int result = package_api_set_favorite(entry.id, entry.version, 1);
    ui_set_status(state, result == PACKAGE_API_OK ? "Added to account favorites."
        : package_api_error_text(result), result == PACKAGE_API_OK
        ? COLOR_LIGHT_GREEN : COLOR_LIGHT_RED);
}

void package_manager_run(void) {
    PackageUiState state = {0};
    state.columns = console_get_framebuffer_width() / 8U;
    state.rows = console_get_framebuffer_height() / 16U;
    state.status_color = COLOR_LIGHT_CYAN;
    ui_copy(state.status, sizeof(state.status), "Loading package catalog ...");
    if (state.columns < 64U || state.rows < 20U) {
        console_writeln("Package Manager needs a display of at least 64x20 text cells.");
        return;
    }
    ui_draw_list(&state);
    int refresh_result = package_manager_refresh();
    if (refresh_result != PACKAGE_MANAGER_OK)
        ui_set_status(&state, package_manager_error_text(refresh_result), COLOR_LIGHT_RED);
    else if (package_manager_count() == 0U)
        ui_set_status(&state, "No packages are available. Press R to refresh.", COLOR_YELLOW);
    else ui_set_status(&state, "Catalog loaded. Select a package with Up/Down.", COLOR_LIGHT_GREEN);

    for (;;) {
        if (state.details_open) ui_draw_details(&state);
        else {
            ui_draw_list(&state);
            if (state.repository_settings_open) ui_draw_repository_settings(&state);
            else if (state.api_form != UI_API_FORM_NONE) ui_draw_api_form(&state);
            else if (state.api_view != UI_API_VIEW_NONE) ui_draw_api_view(&state);
        }
        KeyEvent event = keyboard_read_event();
        if (state.repository_settings_open) {
            ui_handle_repository_settings(&state, event);
            continue;
        }
        if (state.api_form != UI_API_FORM_NONE) {
            ui_handle_api_form(&state, event);
            continue;
        }
        if (state.api_view == UI_API_VIEW_ACCOUNT) {
            ui_handle_api_account_view(&state, event);
            continue;
        }
        if (state.api_view != UI_API_VIEW_NONE) {
            ui_handle_api_list_view(&state, event);
            continue;
        }
        if (state.details_open) {
            if (event.type == KEY_EVENT_ENTER || (event.type == KEY_EVENT_CHARACTER
                    && event.character == 27)) state.details_open = 0;
            else if (event.type == KEY_EVENT_CHARACTER) {
                char key = ui_lower(event.character);
                if (key == 'i') ui_install(&state);
                else if (key == 'u') ui_remove(&state);
                else if (key == 'f') ui_favorite(&state);
                else if (key == 'b') ui_add_remote_favorite(&state);
                else if (key == 'a') {
                    state.details_open = 0;
                    ui_open_account(&state);
                }
            }
            continue;
        }
        if (event.type == KEY_EVENT_CHARACTER && (event.character == 27
                || ui_lower(event.character) == 'q')) break;
        if (event.type == KEY_EVENT_UP && state.selected > 0U) { state.selected--; state.confirm_remove = 0; }
        else if (event.type == KEY_EVENT_DOWN && state.selected + 1U < package_manager_count()) { state.selected++; state.confirm_remove = 0; }
        else if (event.type == KEY_EVENT_HOME) state.selected = 0U;
        else if (event.type == KEY_EVENT_END && package_manager_count() != 0U)
            state.selected = package_manager_count() - 1U;
        else if (event.type == KEY_EVENT_ENTER && package_manager_count() != 0U) ui_show_details(&state);
        else if (event.type == KEY_EVENT_CHARACTER) {
            char key = ui_lower(event.character);
            if (key == 'r') { state.confirm_remove = 0; ui_refresh(&state); }
            else if (key == 'c') { state.confirm_remove = 0; ui_open_repository_settings(&state); }
            else if (key == 'a') { state.confirm_remove = 0; ui_open_account(&state); }
            else if (key == 'p') { state.confirm_remove = 0; ui_open_upload(&state); }
            else if (key == 'b' && package_manager_count() != 0U)
                ui_add_remote_favorite(&state);
            else if (key == 'i' && package_manager_count() != 0U) { state.confirm_remove = 0; ui_install(&state); }
            else if (key == 'u' && package_manager_count() != 0U) ui_remove(&state);
            else if (key == 'f' && package_manager_count() != 0U) { state.confirm_remove = 0; ui_favorite(&state); }
        }
        uint32_t capacity = state.rows - 8U;
        if (state.selected < state.first_visible) state.first_visible = state.selected;
        if (state.selected >= state.first_visible + capacity)
            state.first_visible = state.selected - capacity + 1U;
        if (!state.confirm_remove && state.status_color == COLOR_YELLOW
            && event.type == KEY_EVENT_UP) ui_set_status(&state, "", COLOR_LIGHT_CYAN);
    }
    console_set_cursor_visible(1);
    console_set_color(COLOR_LIGHT_GRAY, COLOR_BLACK);
    console_clear();
}