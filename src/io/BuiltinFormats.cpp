#include "io/FileFormat.h"
#include "io/EvcFormat.h"
#include "io/ObjFormat.h"
#include "io/SkpFormat.h"

// The one place file formats are listed.
void registerBuiltinFormats(FormatRegistry& r) {
    r.add(std::make_unique<EvcFormat>());  // first: the native format is the default
    r.add(std::make_unique<ObjFormat>());
    r.add(std::make_unique<SkpFormat>());
}
