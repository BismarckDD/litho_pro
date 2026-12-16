#include "processlibrary.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

class ProcessLibraryTest final : public QObject {
    Q_OBJECT

private slots:
    void builtinTypesCoverLegacyWorkflowSteps();
    void defaultParametersKeepLegacyKeys();
    void effectiveParametersApplyPresets();
    void setEntriesValidatesIdentity();
    void v2SettingsRoundTrip();
    void migratesV1Settings();
    void variantVisibleHonoursCondition();
    void basicPropertiesUseSchema();
    void makeEntryFromTypeGeneratesUniqueIds();
    void p1ParametersDefaultToLegacyBehavior();
    void planarizationHasIndependentSubtypes();
    void migratesLegacyPlanarizationSettings();
};

void ProcessLibraryTest::builtinTypesCoverLegacyWorkflowSteps()
{
    const QVector<ProcessTypeDefinition>& types = ProcessLibrary::builtinTypes();
    // substrate + Deposition 族(组+5子+coat) + Lithography 族(组+曝光) +
    // Etch 族(组+basic/straight/taper 3 子+4 预留) + CMP 族(组+2 子) +
    // Doping 族(组+2 预留)。
    QCOMPARE(types.size(), 24);
    for (int legacy = 0; legacy <= 5; ++legacy) {
        const QString typeId = ProcessLibrary::typeIdForLegacy(legacy);
        QVERIFY2(!typeId.isEmpty(), qPrintable(QStringLiteral("legacy %1").arg(legacy)));
        const ProcessTypeDefinition* type = ProcessLibrary::findType(typeId);
        QVERIFY(type);
        QCOMPARE(type->legacyType, legacy);
        QCOMPARE(ProcessLibrary::legacyTypeFor(typeId), legacy);
    }
    // 同类型多条目：每个可实例化类型都有内置条目；父工艺不生成条目。
    ProcessLibrary library;
    for (const ProcessTypeDefinition& type : types) {
        const ProcessEntry* entry = library.findEntry(type.typeId);
        if (type.isGroup) {
            QVERIFY(!entry);
            continue;
        }
        QVERIFY(entry);
        QCOMPARE(entry->typeId, type.typeId);
        QVERIFY(entry->builtin);
        QVERIFY(entry->enabled);
    }
    // CMP 族命名对齐 Coventor（CMP / Reference CMP / Stopping CMP）。
    const ProcessTypeDefinition* cmp = ProcessLibrary::findType(QStringLiteral("planarization"));
    QVERIFY(cmp);
    QCOMPARE(cmp->family, QStringLiteral("CMP（化学机械抛光）"));
    QCOMPARE(ProcessLibrary::findType(QStringLiteral("planarization.reference"))->defaultName,
             QStringLiteral("Reference CMP（参考面停止）"));
    QCOMPARE(ProcessLibrary::findType(QStringLiteral("planarization.stopping"))->defaultName,
             QStringLiteral("Stopping CMP（停止层抛光）"));
    // Doping 族保留配置，但在浓度场求解器接入前不可执行。
    const ProcessTypeDefinition* implant = ProcessLibrary::findType(QStringLiteral("doping.implant"));
    QVERIFY(implant);
    QCOMPARE(implant->family, QStringLiteral("Doping（掺杂）"));
    QVERIFY(!implant->available);
    QVERIFY(!ProcessLibrary::findType(QStringLiteral("doping.diffusion"))->available);
    // Etch 族：对齐 Coventor 的 7 子类；旧 typeId "etch"（父工艺）解析到默认子工艺。
    QCOMPARE(ProcessLibrary::resolveTypeId(QStringLiteral("etch"), {}),
             QStringLiteral("etch.basic"));
    QCOMPARE(ProcessLibrary::typeIdForLegacy(4), QStringLiteral("etch.basic"));
    QCOMPARE(ProcessLibrary::defaultParametersForType(QStringLiteral("etch.straight"))
                 .value(QStringLiteral("profile")).toString(),
             QStringLiteral("straight"));
    QCOMPARE(ProcessLibrary::defaultParametersForType(QStringLiteral("etch.taper"))
                 .value(QStringLiteral("profile")).toString(),
             QStringLiteral("taper"));
    for (const QString& typeId : {QStringLiteral("etch.profile"),
                                 QStringLiteral("etch.sweep"),
                                 QStringLiteral("etch.crystal"),
                                 QStringLiteral("etch.multi")}) {
        const ProcessTypeDefinition* etchType = ProcessLibrary::findType(typeId);
        QVERIFY(etchType);
        QVERIFY(!etchType->available);
        QCOMPARE(etchType->parentTypeId, QStringLiteral("etch"));
    }
}

void ProcessLibraryTest::defaultParametersKeepLegacyKeys()
{
    // 参数键名与旧 defaultParameters() 逐字一致（见 PROCESS_LIBRARY_DESIGN.md §6）。
    const QVariantMap substrate =
        ProcessLibrary::defaultParametersForType(QStringLiteral("substrate.setup"));
    QCOMPARE(substrate.value(QStringLiteral("material")).toInt(), 1);
    QCOMPARE(substrate.value(QStringLiteral("thickness")).toInt(), 300);

    const QVariantMap exposure =
        ProcessLibrary::defaultParametersForType(QStringLiteral("exposure"));
    QCOMPARE(exposure.value(QStringLiteral("resist")).toInt(), 3);
    QCOMPARE(exposure.value(QStringLiteral("source")).toString(), QStringLiteral("KrF"));
    QCOMPARE(exposure.value(QStringLiteral("wavelength")).toDouble(), 248.0);
    QCOMPARE(exposure.value(QStringLiteral("dose")).toDouble(), 25.0);
    QCOMPARE(exposure.value(QStringLiteral("sidewallAngle")).toDouble(), 85.0);
    QCOMPARE(exposure.value(QStringLiteral("edgeRoughness")).toDouble(), 25.0);
    QCOMPARE(exposure.value(QStringLiteral("pattern")).toInt(), 0);
    QCOMPARE(exposure.value(QStringLiteral("pitch")).toInt(), 400);
    QCOMPARE(exposure.value(QStringLiteral("opening")).toInt(), 200);

    const QVariantMap etch = ProcessLibrary::defaultParametersForType(QStringLiteral("etch.basic"));
    QCOMPARE(etch.value(QStringLiteral("target")).toInt(), 2);
    QCOMPARE(etch.value(QStringLiteral("resist")).toInt(), 3);
    QCOMPARE(etch.value(QStringLiteral("depth")).toInt(), 150);
    QCOMPARE(etch.value(QStringLiteral("sidewallAngle")).toDouble(), 82.0);
    QCOMPARE(etch.value(QStringLiteral("depthNonuniformity")).toDouble(), 8.0);
    QCOMPARE(etch.value(QStringLiteral("sidewallRoughness")).toDouble(), 25.0);
    // resistLoss 由暗参数升格为正式参数，默认值与 EtchParameters 一致。
    QCOMPARE(etch.value(QStringLiteral("resistLoss")).toInt(), 1);

    const QVariantMap planarization =
        ProcessLibrary::defaultParametersForType(QStringLiteral("planarization.reference"));
    QCOMPARE(planarization.value(QStringLiteral("overPolish")).toInt(), 0);
    QVERIFY(!planarization.contains(QStringLiteral("stop")));
}

void ProcessLibraryTest::effectiveParametersApplyPresets()
{
    ProcessLibrary library;
    ProcessEntry entry = library.makeEntryFromType(QStringLiteral("etch.basic"));
    entry.presetParameters.insert(QStringLiteral("depth"), 300);
    entry.presetParameters.insert(QStringLiteral("profile"), QStringLiteral("straight"));
    const QVariantMap values = library.effectiveParameters(entry);
    QCOMPARE(values.value(QStringLiteral("depth")).toInt(), 300);
    QCOMPARE(values.value(QStringLiteral("profile")).toString(), QStringLiteral("straight"));
    QCOMPARE(values.value(QStringLiteral("target")).toInt(), 2);
}

void ProcessLibraryTest::setEntriesValidatesIdentity()
{
    ProcessLibrary library;
    QString error;

    ProcessEntry first = library.makeEntryFromType(QStringLiteral("etch.basic"));
    first.displayName = QStringLiteral("浅槽刻蚀");
    // 对话框草稿阶段：第二个条目需避开草稿中已占用的 ID。
    ProcessEntry second =
        library.makeEntryFromType(QStringLiteral("etch.basic"), {first.entryId});
    second.displayName = QStringLiteral("深硅刻蚀");
    QVERIFY(first.entryId != second.entryId);
    QVERIFY2(library.setEntries({first, second}, &error), qPrintable(error));
    QCOMPARE(library.entries().size(), 2);

    ProcessEntry duplicate = second;
    duplicate.entryId = first.entryId;
    QVERIFY(!library.setEntries({first, duplicate}, &error));
    QVERIFY(!error.isEmpty());

    ProcessEntry disabled = first;
    disabled.enabled = false;
    QVERIFY(!library.setEntries({disabled}, &error));

    ProcessEntry unknown = first;
    unknown.typeId = QStringLiteral("does.not.exist");
    QVERIFY(!library.setEntries({unknown}, &error));
}

void ProcessLibraryTest::v2SettingsRoundTrip()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("settings.ini"));

    {
        QSettings settings(path, QSettings::IniFormat);
        ProcessLibrary library;
        ProcessEntry entry = library.makeEntryFromType(QStringLiteral("coat"));
        entry.displayName = QStringLiteral("厚胶涂覆");
        entry.presetParameters.insert(QStringLiteral("thickness"), 350);
        QVERIFY(library.setEntries(
            {library.entries().first(), library.entries().at(1), entry}, nullptr));
        // 保持至少一个启用条目
        QVector<ProcessEntry> entries = library.entries();
        for (ProcessEntry& item : entries) item.enabled = true;
        QVERIFY(library.setEntries(entries, nullptr));
        library.save(settings);
        settings.sync();
    }
    {
        QSettings settings(path, QSettings::IniFormat);
        ProcessLibrary loaded;
        loaded.load(settings);
        QVERIFY(loaded.entries().size() >= 3);
        const ProcessEntry* custom = nullptr;
        for (const ProcessEntry& entry : loaded.entries())
            if (entry.displayName == QStringLiteral("厚胶涂覆")) custom = &entry;
        QVERIFY(custom);
        QCOMPARE(custom->typeId, QStringLiteral("coat"));
        QCOMPARE(custom->presetParameters.value(QStringLiteral("thickness")).toInt(), 350);
    }
}

void ProcessLibraryTest::migratesV1Settings()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("settings.ini"));

    {
        QSettings settings(path, QSettings::IniFormat);
        settings.setValue(QStringLiteral("processLibrary/1/name"), QStringLiteral("薄膜沉积"));
        settings.setValue(QStringLiteral("processLibrary/1/enabled"), false);
        settings.setValue(QStringLiteral("processLibrary/4/name"), QStringLiteral("硅刻蚀"));
        settings.setValue(QStringLiteral("processLibrary/4/enabled"), true);
        settings.sync();
    }
    {
        QSettings settings(path, QSettings::IniFormat);
        ProcessLibrary library;
        library.load(settings);
        // legacy=1 沉积族拆分为多个子类型；v1 名称/启用迁移到默认子类型 conformal。
        const ProcessEntry* deposition = library.findEntry(QStringLiteral("deposition.conformal"));
        const ProcessEntry* etch = library.findEntry(QStringLiteral("etch.basic"));
        QVERIFY(deposition);
        QVERIFY(etch);
        QCOMPARE(deposition->displayName, QStringLiteral("薄膜沉积"));
        QVERIFY(!deposition->enabled);
        QCOMPARE(etch->displayName, QStringLiteral("硅刻蚀"));
        QVERIFY(etch->enabled);
    }
}

void ProcessLibraryTest::variantVisibleHonoursCondition()
{
    ParamSchema schema;
    schema.key = QStringLiteral("sidewallAngle");
    schema.visibleWhen = QStringLiteral("profile==taper");

    QVariantMap parameters;
    parameters.insert(QStringLiteral("profile"), QStringLiteral("taper"));
    QVERIFY(ProcessLibrary::variantVisible(schema, parameters));
    parameters.insert(QStringLiteral("profile"), QStringLiteral("straight"));
    QVERIFY(!ProcessLibrary::variantVisible(schema, parameters));

    ParamSchema always;
    always.key = QStringLiteral("depth");
    QVERIFY(ProcessLibrary::variantVisible(always, parameters));
}

void ProcessLibraryTest::basicPropertiesUseSchema()
{
    QVariantMap parameters = ProcessLibrary::defaultParametersForType(QStringLiteral("etch.basic"));
    const QString summary = ProcessLibrary::basicPropertiesFor(QStringLiteral("etch.basic"), parameters);
    QVERIFY(!summary.isEmpty());
    QVERIFY(summary.contains(QStringLiteral("刻蚀深度")));
    // 变体键本身不上屏。
    QVERIFY(!summary.contains(QStringLiteral("轮廓模式")));
    // 隐藏的分支参数不上屏（默认 profile==taper，sidewallAngle 可见）。
    QVERIFY(summary.contains(QStringLiteral("刻蚀侧壁角")));
    parameters.insert(QStringLiteral("profile"), QStringLiteral("straight"));
    const QString straight = ProcessLibrary::basicPropertiesFor(QStringLiteral("etch.basic"), parameters);
    QVERIFY(!straight.contains(QStringLiteral("刻蚀侧壁角")));
}

void ProcessLibraryTest::makeEntryFromTypeGeneratesUniqueIds()
{
    ProcessLibrary library;
    const ProcessEntry a = library.makeEntryFromType(QStringLiteral("etch.basic"));
    QVERIFY(library.setEntries({a}, nullptr));
    // 已入库的 ID 会被避开。
    const ProcessEntry b = library.makeEntryFromType(QStringLiteral("etch.basic"));
    QVERIFY(!b.entryId.isEmpty());
    QVERIFY(b.entryId != a.entryId);
    QVERIFY(!library.findEntry(b.entryId));
    // 草稿中连续生成也不会撞号。
    const ProcessEntry c =
        library.makeEntryFromType(QStringLiteral("etch.basic"), {a.entryId, b.entryId});
    QVERIFY(c.entryId != a.entryId);
    QVERIFY(c.entryId != b.entryId);
}

void ProcessLibraryTest::p1ParametersDefaultToLegacyBehavior()
{
    // P1 新参数的默认值必须保持旧行为（PROCESS_LIBRARY_DESIGN.md §9 P1 验收）。
    const QVariantMap exposure =
        ProcessLibrary::defaultParametersForType(QStringLiteral("exposure"));
    QCOMPARE(exposure.value(QStringLiteral("bias")).toDouble(), 0.0);
    QCOMPARE(exposure.value(QStringLiteral("maskShiftX")).toDouble(), 0.0);
    QCOMPARE(exposure.value(QStringLiteral("maskShiftY")).toDouble(), 0.0);
    QCOMPARE(exposure.value(QStringLiteral("noiseType")).toString(),
             QStringLiteral("spatial"));
    QCOMPARE(exposure.value(QStringLiteral("corrLength")).toDouble(), 0.0);
    QCOMPARE(exposure.value(QStringLiteral("noiseSeed")).toInt(), 0);

    // 沉积族拆分为 Conformal / Planar 等子工艺；父工艺默认解析到 conformal。
    QCOMPARE(ProcessLibrary::resolveTypeId(QStringLiteral("deposition"), {}),
             QStringLiteral("deposition.conformal"));
    const QVariantMap deposition =
        ProcessLibrary::defaultParametersForType(QStringLiteral("deposition"));
    QCOMPARE(deposition.value(QStringLiteral("material")).toInt(), 2);
    QCOMPARE(deposition.value(QStringLiteral("thickness")).toInt(), 150);
    QVERIFY(deposition.value(QStringLiteral("strip")).toBool());

    const QVariantMap etch = ProcessLibrary::defaultParametersForType(QStringLiteral("etch.basic"));
    QCOMPARE(etch.value(QStringLiteral("profile")).toString(), QStringLiteral("taper"));

    const QVariantMap reference =
        ProcessLibrary::defaultParametersForType(QStringLiteral("planarization.reference"));
    QCOMPARE(reference.value(QStringLiteral("overPolish")).toInt(), 0);
    QCOMPARE(reference.value(QStringLiteral("dishing")).toDouble(), 0.0);
    QVERIFY(!reference.contains(QStringLiteral("stopMaterial")));

    const QVariantMap stopping =
        ProcessLibrary::defaultParametersForType(QStringLiteral("planarization.stopping"));
    QCOMPARE(stopping.value(QStringLiteral("stopMaterial")).toInt(), 2);
    QCOMPARE(stopping.value(QStringLiteral("overPolish")).toInt(), 0);
    QCOMPARE(stopping.value(QStringLiteral("dishing")).toDouble(), 0.0);
    QVERIFY(!stopping.contains(QStringLiteral("stop")));

    // RCWA 分支使用已计算光强执行简化正胶阈值显影。
    const ProcessTypeDefinition* exposureType =
        ProcessLibrary::findType(QStringLiteral("exposure"));
    QVERIFY(exposureType);
    for (const VariantBranch& branch : exposureType->branches) {
        QVERIFY(branch.live);
    }
    // 沉积变体分支均为 live。
    for (const QString& typeId : {QStringLiteral("deposition")}) {
        const ProcessTypeDefinition* definition = ProcessLibrary::findType(typeId);
        QVERIFY(definition);
        for (const VariantBranch& branch : definition->branches)
            QVERIFY2(branch.live, qPrintable(typeId + QStringLiteral("/") + branch.value));
    }
}

void ProcessLibraryTest::planarizationHasIndependentSubtypes()
{
    const ProcessTypeDefinition* parent =
        ProcessLibrary::findType(QStringLiteral("planarization"));
    const ProcessTypeDefinition* reference =
        ProcessLibrary::findType(QStringLiteral("planarization.reference"));
    const ProcessTypeDefinition* stopping =
        ProcessLibrary::findType(QStringLiteral("planarization.stopping"));
    QVERIFY(parent);
    QVERIFY(reference);
    QVERIFY(stopping);
    QVERIFY(parent->isGroup);
    QCOMPARE(reference->parentTypeId, parent->typeId);
    QCOMPARE(stopping->parentTypeId, parent->typeId);
    QCOMPARE(reference->legacyType, 5);
    QCOMPARE(stopping->legacyType, 5);
    QCOMPARE(ProcessLibrary::typeIdForLegacy(5), reference->typeId);
    QCOMPARE(ProcessLibrary::legacyTypeFor(stopping->typeId), 5);

    // 两个子工艺有独立 schema，不再通过 stop 下拉框混用参数。
    const QVariantMap referenceDefaults =
        ProcessLibrary::defaultParametersForType(reference->typeId);
    const QVariantMap stoppingDefaults =
        ProcessLibrary::defaultParametersForType(stopping->typeId);
    QVERIFY(!referenceDefaults.contains(QStringLiteral("stop")));
    QVERIFY(!referenceDefaults.contains(QStringLiteral("stopMaterial")));
    QVERIFY(!stoppingDefaults.contains(QStringLiteral("stop")));
    QVERIFY(stoppingDefaults.contains(QStringLiteral("stopMaterial")));
    QVERIFY(referenceDefaults.contains(QStringLiteral("overPolish")));
    QVERIFY(stoppingDefaults.contains(QStringLiteral("overPolish")));

    QVariantMap legacyParameters;
    legacyParameters.insert(QStringLiteral("stop"), QStringLiteral("onMaterial"));
    QCOMPARE(ProcessLibrary::resolveTypeId(parent->typeId, legacyParameters),
             stopping->typeId);
    legacyParameters[QStringLiteral("stop")] = QStringLiteral("lowestPlane");
    QCOMPARE(ProcessLibrary::resolveTypeId(parent->typeId, legacyParameters),
             reference->typeId);

    ProcessLibrary library;
    QVERIFY(!library.findEntry(parent->typeId));
    QVERIFY(library.makeEntryFromType(parent->typeId).entryId.isEmpty());
    ProcessEntry invalid;
    invalid.entryId = QStringLiteral("invalid.parent");
    invalid.typeId = parent->typeId;
    invalid.displayName = QStringLiteral("不可实例化");
    QString error;
    QVERIFY(!library.setEntries({invalid}, &error));
    QVERIFY(!error.isEmpty());

    const QString oldSummary =
        ProcessLibrary::basicPropertiesFor(parent->typeId,
                                          {{QStringLiteral("stop"), QStringLiteral("onMaterial")}});
    QVERIFY(oldSummary.contains(QStringLiteral("停止层材料")));
}

void ProcessLibraryTest::migratesLegacyPlanarizationSettings()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("settings.ini"));
    const QString prefix = QStringLiteral("processLibrary/v2/entries/planarization");
    {
        QSettings settings(path, QSettings::IniFormat);
        settings.setValue(prefix + QStringLiteral("/typeId"), QStringLiteral("planarization"));
        settings.setValue(prefix + QStringLiteral("/name"), QStringLiteral("材料停止平坦化"));
        settings.setValue(prefix + QStringLiteral("/enabled"), true);
        settings.setValue(prefix + QStringLiteral("/builtin"), true);
        settings.setValue(prefix + QStringLiteral("/params/stop"), QStringLiteral("onMaterial"));
        settings.setValue(prefix + QStringLiteral("/params/stopMaterial"), 4);
        settings.setValue(prefix + QStringLiteral("/params/overPolish"), 100);
        settings.sync();
    }
    {
        QSettings settings(path, QSettings::IniFormat);
        ProcessLibrary library;
        library.load(settings);
        const ProcessEntry* stopping =
            library.findEntry(QStringLiteral("planarization.stopping"));
        const ProcessEntry* reference =
            library.findEntry(QStringLiteral("planarization.reference"));
        QVERIFY(stopping);
        QVERIFY(reference); // 拆分后自动补齐另一个内置子工艺。
        QCOMPARE(stopping->displayName, QStringLiteral("材料停止平坦化"));
        QCOMPARE(stopping->presetParameters.value(QStringLiteral("stopMaterial")).toInt(), 4);
        QCOMPARE(stopping->presetParameters.value(QStringLiteral("overPolish")).toInt(), 100);
        QVERIFY(!stopping->presetParameters.contains(QStringLiteral("stop")));
        QCOMPARE(library.effectiveParameters(*stopping).value(QStringLiteral("stopMaterial")).toInt(),
                 4);
        library.save(settings);
        settings.sync();
    }
    {
        // 迁移后的 v2 再读取：旧条目保留 + 全部内置类型自动补齐（本环境无其他用户条目）。
        QSettings settings(path, QSettings::IniFormat);
        ProcessLibrary library;
        library.load(settings);
        // 内置可实例化类型总数 = 24 类型 - 5 个父工艺组 = 19。
        QCOMPARE(library.entries().size(), 19);
        QVERIFY(library.findEntry(QStringLiteral("planarization.reference")));
        QVERIFY(library.findEntry(QStringLiteral("planarization.stopping")));
    }
}

QTEST_APPLESS_MAIN(ProcessLibraryTest)
#include "test_processlibrary.moc"
