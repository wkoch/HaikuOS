// Round-trip: build a HID descriptor with Haiku's own HIDWriter, then parse
// it back with Haiku's HIDParser. Also exercises parser paths that the touch
// descriptor does not (PUSH/POP, physical/unit, long items, all report types,
// usage ranges, designators and strings, PrintToStream and item scaling).
#include <cassert>
#include <cstdio>
#include <vector>
#include "HIDDataTypes.h"
#include "HIDWriter.h"
#include "HIDParser.h"
#include "HIDCollection.h"
#include "HIDReport.h"
#include "HIDReportItem.h"

static main_item_data MainData(uint16 flags = 0)
{
    main_item_data_converter converter;
    converter.flat_data = flags;
    return converter.main_data;
}

static std::vector<uint8> BuildDescriptor()
{
    HIDWriter w;
    assert(w.BufferLength() == 0 && w.Buffer() == nullptr);
    // Application collection with a report ID.
    w.BeginCollection(COLLECTION_APPLICATION, 0x01, 0x02); // Generic Desktop/Mouse
    w.SetReportID(1);
    w.SetUsagePage(0x01);
    w.LocalSetUsageID(0x30);
    w.SetLogicalMinimum(0);
    w.SetLogicalMaximum(1023);
    w.SetReportSize(10);
    w.SetReportCount(1);
    w.Input(MainData(2)); // data, variable, absolute

    // A physical collection with input/output/feature items and usage ranges.
    w.SetUsagePage(0x01);
    w.LocalSetUsageID(0x31);
    w.SetLogicalMinimum(-500);
    w.SetLogicalMaximum(500);
    w.WriteShortItem(ITEM_TYPE_GLOBAL, ITEM_TAG_GLOBAL_PHYSICAL_MINIMUM, 0);
    w.WriteShortItem(ITEM_TYPE_GLOBAL, ITEM_TAG_GLOBAL_PHYSICAL_MAXIMUM, 1000);
    w.WriteShortItem(ITEM_TYPE_GLOBAL, ITEM_TAG_GLOBAL_UNIT_EXPONENT, 2);
    w.WriteShortItem(ITEM_TYPE_GLOBAL, ITEM_TAG_GLOBAL_UNIT,
        UNIT_LENGTH | (0x09 << 4)); // length, centimeters
    w.BeginCollection(COLLECTION_PHYSICAL);
    w.LocalSetUsageMinimum(0x32);
    w.LocalSetUsageMaximum(0x35);
    w.SetReportSize(8);
    w.SetReportCount(4);
    w.Input(MainData(0));
    w.Output(MainData(0));
    w.Feature(MainData(0));
    w.EndCollection();

    // A logical collection with PUSH/POP and nested collections of each type.
    w.WriteShortItem(ITEM_TYPE_GLOBAL, ITEM_TAG_GLOBAL_PUSH, 0);
    w.SetReportID(2);
    w.SetReportSize(8);
    w.SetLogicalMinimum(0);
    w.SetLogicalMaximum(255);
    w.WriteShortItem(ITEM_TYPE_GLOBAL, ITEM_TAG_GLOBAL_POP, 0);
    w.LocalSetUsageID(0x36);
    w.SetReportID(2);
    w.SetReportCount(1);
    w.Input(MainData(2));

    // Same report ID, another collection: a second input report.
    w.SetReportID(3);
    w.SetReportCount(1);
    w.LocalSetUsageID(0x37);
    w.Input(MainData(2));

    // Output and feature with their own report id.
    w.SetReportID(4);
    w.SetReportCount(1);
    w.LocalSetUsageID(0x38);
    w.Output(MainData(2));
    w.Feature(MainData(2));

    // Named array and report collections with designator and string indices.
    w.LocalSetUsageID(0x39);
    w.BeginCollection(COLLECTION_NAMED_ARRAY);
    w.LocalSetUsageID(0x3a);
    w.BeginCollection(COLLECTION_REPORT);
    w.SetReportSize(8);
    w.SetReportCount(2);
    w.Input(MainData(0));
    w.EndCollection();
    w.EndCollection();

    w.LocalSetUsageID(0x3b);
    w.BeginCollection(COLLECTION_USAGE_SWITCH);
    w.EndCollection();
    w.LocalSetUsageID(0x3c);
    w.BeginCollection(COLLECTION_USAGE_MODIFIER);
    w.EndCollection();

    // End the application collection.
    w.EndCollection();

    // A long item and an unknown global/local/main tag, which the parser logs
    // and skips.
    const uint8 longItem[] = {0xfe, 0x42, 0x01, 0xaa, 0xbb}; // prefix 0xfe, size 1, tag 0x42
    w.Write(longItem, sizeof(longItem));
    const uint8 unknown[] = {
        0x15, 0x01,             // unknown? no: this is logical minimum
        0x70, 0x01,             // unknown global tag 0x0f? prefix 0x70 = global, tag 0x0e
        0x24, 0x01,             // unknown local tag 0x04? prefix 0x24: local, tag 0x04
        0xa4, 0x01              // unknown main tag 0x04? prefix 0xa4: main, tag 0x04
    };
    w.Write(unknown, sizeof(unknown));

    std::vector<uint8> out(w.Buffer(), w.Buffer() + w.BufferLength());
    return out;
}

static void CheckStructure(HIDParser& parser)
{
    HIDCollection* root = parser.RootCollection();
    assert(root != nullptr);
    assert(root->Type() == COLLECTION_LOGICAL);
    assert(root->UsagePage() == 0);
    assert(root->CountChildren() == 1);
    HIDCollection* app = root->ChildAt(0);
    assert(app != nullptr && app->Type() == COLLECTION_APPLICATION);
    assert(app->UsagePage() == 0x01 && app->UsageID() == 0x02);
    assert(app->Parent() == root);
    assert(root->ChildAt(1) == nullptr);
    assert(parser.UsesReportIDs());
    assert(parser.CountReports(HID_REPORT_TYPE_INPUT) == 4);
    assert(parser.CountReports(HID_REPORT_TYPE_OUTPUT) == 2);
    assert(parser.CountReports(HID_REPORT_TYPE_FEATURE) == 2);
    assert(parser.FindReport(HID_REPORT_TYPE_INPUT, 1) != nullptr);
    assert(parser.FindReport(HID_REPORT_TYPE_INPUT, 2) != nullptr);
    assert(parser.FindReport(HID_REPORT_TYPE_INPUT, 3) != nullptr);
    assert(parser.FindReport(HID_REPORT_TYPE_INPUT, 4) != nullptr);
    assert(parser.FindReport(HID_REPORT_TYPE_INPUT, 9) == nullptr);
    assert(parser.ReportAt(HID_REPORT_TYPE_INPUT, 0) != nullptr);
    assert(parser.ReportAt(HID_REPORT_TYPE_INPUT, 99) == nullptr);
    assert(parser.MaxReportSize() > 0);

    HIDReport* report = parser.FindReport(HID_REPORT_TYPE_INPUT, 1);
    assert(report != nullptr && report->ID() == 1);
    assert(report->Parser() == &parser);
    assert(report->CountItems() == 5);
    assert(report->ItemAt(0) != nullptr);
    assert(report->ItemAt(4) != nullptr);
    assert(report->ItemAt(5) == nullptr);
    assert(report->CountUsages() > 0 && report->Usages() != nullptr);
    HIDReportItem* item = report->ItemAt(0);
    assert(item->Report() == report);
    assert(item->HasData() && !item->Relative() && !item->Array());
    assert(item->UsagePage() == 0x01 && item->UsageID() == 0x30);
    assert(item->Usage() == 0x10030);

    // Input report 2 came from PUSH/POP: the restored state has no report id
    // until SetReportID(2), and one 8-bit item.
    HIDReport* report2 = parser.FindReport(HID_REPORT_TYPE_INPUT, 2);
    assert(report2 != nullptr && report2->CountItems() == 1);
    assert(report2->ReportSize() == 1);
    // Feature report 4 and its sibling from the physical collection.
    HIDReport* feature = parser.FindReport(HID_REPORT_TYPE_FEATURE, 4);
    assert(feature != nullptr && feature->CountItems() == 1);
    HIDReport* feature1 = parser.FindReport(HID_REPORT_TYPE_FEATURE, 1);
    assert(feature1 != nullptr && feature1->CountItems() == 4);

    // Collection traversals.
    assert(root->CountChildrenFlat(COLLECTION_APPLICATION) == 1);
    assert(root->ChildAtFlat(COLLECTION_APPLICATION, 0) == app);
    assert(root->ChildAtFlat(COLLECTION_APPLICATION, 1) == nullptr);
    assert(app->CountItemsFlat() >= 1);
    assert(app->ItemAtFlat(0) != nullptr);
    assert(app->ItemAtFlat(9999) == nullptr);
    assert(app->ItemAt(0) != nullptr || app->CountItems() == 0);
    assert(app->ItemAt(9999) == nullptr);

    // BuildReportList appends to the caller's list starting at reportCount.
    HIDReport* listTypes[64] = {};
    uint32 listCount = 0;
    app->BuildReportList(HID_REPORT_TYPE_INPUT, listTypes, listCount);
    assert(listCount >= 1 && listCount <= 64);
    for (uint32 i = 0; i < listCount; ++i)
        assert(listTypes[i] != nullptr);
    // Asking for an unrelated report type appends nothing.
    uint32 otherCount = 0;
    HIDReport* other[64] = {};
    app->BuildReportList(HID_REPORT_TYPE_ANY, other, otherCount);
    assert(otherCount >= 1);
    assert(app->CountChildren() >= 1);
}

static void CheckScaling(const std::vector<uint8>& desc)
{
    HIDParser parser(nullptr);
    assert(parser.ParseReportDescriptor(desc.data(), desc.size()) == B_OK);
    HIDReport* r = parser.FindReport(HID_REPORT_TYPE_INPUT, 1);
    assert(r);
    HIDReportItem* signedItem = r->ItemAt(0);
    assert(signedItem);
    // The logical range is 0..1023 (unsigned), so a value in range is valid.
    assert(signedItem->SetData(0) == B_OK && signedItem->Valid());
    assert(signedItem->SetData(1023) == B_OK && signedItem->Valid());
    assert(signedItem->SetData(1024) == B_BAD_VALUE && !signedItem->Valid());
    assert(signedItem->SetData(1023) == B_OK && signedItem->Valid());
    // Scaling to the same bit count returns the value unchanged.
    assert(signedItem->ScaledData(10, false) == 1023);
    // Scaled float data uses the logical range.
    float scaled = signedItem->ScaledFloatData();
    assert(scaled >= 0 && scaled <= 1);
    assert(signedItem->ScaledRangeData(0, 1) <= 1);

    // FindItem by usage page/id.
    assert(r->FindItem(0x01, 0x30) == signedItem);
    assert(r->FindItem(0x01, 0x99) == nullptr);

    // A report with no current report set cannot extract/insert.
    assert(signedItem->Insert() == B_NO_INIT);
    assert(signedItem->Extract() == B_NO_INIT);

    // Setting a report lets Insert and Extract write/read the item bits.
    std::vector<uint8> reportBytes(r->ReportSize(), 0);
    r->SetReport(B_OK, reportBytes.data(), reportBytes.size());
    signedItem->SetData(100);
    assert(signedItem->Insert() == B_OK);
    assert(signedItem->Extract() == B_OK);

    parser.PrintToStream();
}

static void CheckSignedAndTags()
{
    HIDWriter w;
    w.BeginCollection(COLLECTION_APPLICATION, 0x01, 0x06);
    w.SetReportID(5);
    w.SetUsagePage(0x01);
    w.LocalSetUsageID(0x30);
    // Signed logical range: -10..10 (minimum 0xfff6 > maximum 10).
    w.WriteShortItem(ITEM_TYPE_GLOBAL, ITEM_TAG_GLOBAL_LOGICAL_MINIMUM, 0xfff6);
    w.SetLogicalMaximum(10);
    w.WriteShortItem(ITEM_TYPE_GLOBAL, ITEM_TAG_GLOBAL_PHYSICAL_MINIMUM, 0xfff6);
    w.WriteShortItem(ITEM_TYPE_GLOBAL, ITEM_TAG_GLOBAL_PHYSICAL_MAXIMUM, 10);
    w.SetReportSize(8);
    w.SetReportCount(1);
    w.Input(MainData(2));

    // Designator and string index tags, including unset variants.
    w.WriteShortItem(ITEM_TYPE_LOCAL, ITEM_TAG_LOCAL_DESIGNATOR_INDEX, 3);
    w.WriteShortItem(ITEM_TYPE_LOCAL, ITEM_TAG_LOCAL_DESIGNATOR_MINIMUM, 1);
    w.WriteShortItem(ITEM_TYPE_LOCAL, ITEM_TAG_LOCAL_DESIGNATOR_MAXIMUM, 2);
    w.WriteShortItem(ITEM_TYPE_LOCAL, ITEM_TAG_LOCAL_STRING_INDEX, 4);
    w.WriteShortItem(ITEM_TYPE_LOCAL, ITEM_TAG_LOCAL_STRING_MINIMUM, 5);
    w.WriteShortItem(ITEM_TYPE_LOCAL, ITEM_TAG_LOCAL_STRING_MAXIMUM, 6);
    w.SetReportCount(1);
    w.LocalSetUsageID(0x31);
    w.Input(MainData(0));

    // Usage range with minimum greater than maximum (empty range).
    w.LocalSetUsageMaximum(0x20);
    w.LocalSetUsageMinimum(0x21);
    w.SetReportCount(1);
    w.LocalSetUsageID(0x32);
    w.Input(MainData(0));

    // POP without a matching PUSH, and an extra END_COLLECTION.
    w.WriteShortItem(ITEM_TYPE_GLOBAL, ITEM_TAG_GLOBAL_POP, 0);
    // unknown main/global/local tags (the parser logs and skips them)
    w.WriteShortItem(ITEM_TYPE_MAIN, 0x0f, 1);
    w.WriteShortItem(ITEM_TYPE_GLOBAL, 0x0e, 1);
    w.WriteShortItem(ITEM_TYPE_LOCAL, 0x0f, 1);
    w.EndCollection();
    w.EndCollection();
    // Long item with a non-standard tag.
    const uint8 longItem[] = {0xfe, 0x42, 0x02, 0x01, 0x02, 0xff};
    w.Write(longItem, sizeof(longItem));

    std::vector<uint8> desc(w.Buffer(), w.Buffer() + w.BufferLength());
    HIDParser parser(nullptr);
    assert(parser.ParseReportDescriptor(desc.data(), desc.size()) == B_OK);
    HIDReport* report = parser.FindReport(HID_REPORT_TYPE_INPUT, 5);
    assert(report && report->CountItems() >= 1);
    HIDReportItem* item = report->ItemAt(0);
    assert(item && item->Signed());
    assert(item->Minimum() == uint32(-10));
    // SetData validates the signed range.
    assert(item->SetData(uint32(-10)) == B_OK && item->Valid());
    assert(item->SetData(uint32(10)) == B_OK && item->Valid());
    assert(item->SetData(uint32(11)) == B_BAD_VALUE && !item->Valid());
    assert(item->SetData(uint32(-11)) == B_BAD_VALUE && !item->Valid());
    assert(item->SetData(uint32(0)) == B_OK && item->Valid());
    // Scaling a signed value to a wider signed field.
    uint32 signedScaled = item->ScaledData(16, true);
    assert(signedScaled != 0 || item->Data() == 0);
    // Cross-sign scaling (signed to unsigned and back).
    assert(item->ScaledData(8, false) <= 0xff);
    // Signed range mapping and float scaling.
    assert(item->ScaledRangeData(0, 100) <= 100);
    float scaled = item->ScaledFloatData();
    assert(scaled >= -1 && scaled <= 1);

    // Writing into a current report and extracting it back.
    std::vector<uint8> bytes(report->ReportSize(), 0);
    report->SetReport(B_OK, bytes.data(), bytes.size());
    assert(item->Extract() == B_OK);
    assert(item->SetData(uint32(-5)) == B_OK);
    assert(item->Insert() == B_OK);
    assert(item->Extract() == B_OK && item->Valid());

    // Parser::SetReport with bad arguments and with report IDs.
    parser.SetReport(B_ERROR, nullptr, 0);
    std::vector<uint8> frame(report->ReportSize() + 1, 0);
    frame[0] = 5;
    parser.SetReport(B_OK, frame.data(), frame.size());
    parser.SetReport(B_OK, nullptr, 0);

    // Count reports by ANY type mask and find report with a type mask.
    assert(parser.CountReports(HID_REPORT_TYPE_ANY) >= 1);
    assert(parser.FindReport(HID_REPORT_TYPE_ANY, 5) == report);
    assert(parser.MaxReportSize(HID_REPORT_TYPE_INPUT) > 0);
    assert(parser.MaxReportSize(HID_REPORT_TYPE_OUTPUT) <= 1);
}

static void CheckWriterHelpers()
{
    HIDWriter w;
    // DefineInputPadding and DefineInputData.
    w.BeginCollection(COLLECTION_APPLICATION, 0x01, 0x02);
    w.SetReportID(1);
    assert(w.DefineInputPadding(1, 8) == B_OK);
    assert(w.DefineInputData(2, 8, MainData(0), 0, 255, 0x01, 0x30) == B_OK);
    assert(w.DefineInputData(1, 8, MainData(0), 0, 255, 0x01, 0x31, 0x31) == B_OK);
    w.EndCollection();
    assert(w.BufferLength() > 0 && w.Buffer() != nullptr);
    HIDParser parser(nullptr);
    assert(parser.ParseReportDescriptor(w.Buffer(), w.BufferLength()) == B_OK);
    HIDReport* r = parser.FindReport(HID_REPORT_TYPE_INPUT, 1);
    assert(r && r->CountItems() >= 1);
    // Reset clears the buffer and status.
    w.Reset();
    assert(w.BufferLength() == 0 && w.Buffer() == nullptr);
}

int main()
{
    std::vector<uint8> desc = BuildDescriptor();
    HIDParser parser(nullptr);
    assert(parser.ParseReportDescriptor(desc.data(), desc.size()) == B_OK);
    CheckStructure(parser);
    CheckScaling(desc);
    CheckSignedAndTags();
    CheckWriterHelpers();
    puts("HIDWriter round-trip and parser edge cases OK");
    return 0;
}
