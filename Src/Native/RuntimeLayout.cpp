#include "RuntimeLayout.h"

#include "plugin_interface.h"

namespace MainMapRuntimeLayout
{
    /** Resolves all runtime layouts before any MainMap consumer can use them. */
    bool RuntimeLayout::ResolveRequired(IPluginSelf* self, IPluginHookScanner* scanner)
    {
        bool allResolved = true;
        for (PluginFieldSpec* field : _requiredFields)
        {
            if (!PluginVersionMap::ResolveField(scanner, self, *field))
            {
                allResolved = false;
                continue;
            }
            const bool invalidOffsetOrSize = field->offset < 0 || field->resolvedSize == 0;
            const bool missingBitfieldMask = (field->flags & PLUGIN_FIELD_BITFIELD) != 0 && field->boolMask == 0;
            if (invalidOffsetOrSize || missingBitfieldMask)
            {
                scanner->ReportFailure(self, field->key, "required field returned an invalid offset, size, or bitfield mask");
                allResolved = false;
            }
        }
        for (PluginFieldSpec* size : _requiredSizes)
        {
            if (!PluginVersionMap::ResolveField(scanner, self, *size))
            {
                allResolved = false;
                continue;
            }
            if (size->resolvedSize == 0)
            {
                scanner->ReportFailure(self, size->key, "required structure size returned zero");
                allResolved = false;
            }
        }
        return allResolved;
    }
}
