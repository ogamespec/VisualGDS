#include "i18n.h"

// Aggregates the translation table parts defined in i18n_tables_*.cpp.

extern const TrEntry* kTrUiModalsTable;
extern const int kTrUiModalsTableSize;
extern const TrEntry* kTrUi2Table;
extern const int kTrUi2TableSize;
extern const TrEntry* kTrEngineTable;
extern const int kTrEngineTableSize;

int trTableSpanCount() {
    return 3;
}

TrSpan trTableSpan(int index) {
    switch (index) {
        case 0: return {kTrUiModalsTable, kTrUiModalsTableSize};
        case 1: return {kTrUi2Table, kTrUi2TableSize};
        default: return {kTrEngineTable, kTrEngineTableSize};
    }
}
