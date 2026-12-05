#include "editor/gui/register_types.h"

namespace rover
{

    void register_editor_gui()
    {
        // Runtime GUI ownership is scoped to --editor in the composition root.
        // Registration also runs for non-GUI demos; it must not allocate a context.
    }

    void unregister_editor_gui()
    {
        // EditorGui and its backend release runtime resources before device shutdown.
    }

} // namespace rover
