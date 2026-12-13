// Open this project in PrismIDE, build it, then launch PROGRAM.APP
// from the console to save and reload a note.
int main() {
    int loaded = app_data_load();
    if (loaded >= 0) {
        app_write("Saved note: ");
        app_write(app_data_text());
        app_write("\n");
    }
    if (loaded == -1) {
        app_write("The IDE preview cannot save notes. Launch the built package.\n");
        return 0;
    }
    if (loaded < 0) {
        app_write("No readable saved note.\n");
    }
    string note = read_text("New note (Enter alone keeps the old one): ");
    if (string_len(note) == 0) {
        return 0;
    }
    int saved = app_data_save(note);
    if (saved < 0) {
        app_write("Could not save the note. API result: ");
        print(saved);
        return 1;
    }
    app_yield();
    app_write("Saved.\n");
    return 0;
}
