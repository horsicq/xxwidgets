# xxwidgets

A C11 widget library for Windows (WinAPI), Linux (GTK), macOS (AppKit), and
terminal apps. It includes controls, tables, trees, file views, and binary
inspection widgets.

In terminal apps, single-line edit fields and search filters support
**Ctrl+U** to erase text before the cursor and **Ctrl+W** to erase the
previous whitespace-delimited word. Both keep the text after the cursor.
Window shortcuts take precedence.

Add the project with CMake and link `xxwidgets::xxwidgets`.
See the [public headers](include/xxwidgets/) for optional components.
The [code view](docs/CODEVIEW.md) shows source code with pluggable syntax
highlighting (Python and JavaScript included).

License: [MIT](LICENSE).
