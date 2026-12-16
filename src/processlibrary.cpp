#include "processlibrary.h"

#include <QSet>
#include <QSettings>

#include <algorithm>

namespace {

QString variantValue(const QString& key, const QVariantMap& parameters)
{
    return parameters.value(key).toString();
}

ParamSchema intParam(const QString& key, const QString& label, ParamCategory category,
                     const QString& unit, int defaultValue, int minValue, int maxValue,
                     double step = 0.0)
{
    ParamSchema schema;
    schema.key = key;
    schema.label = label;
    schema.kind = ParamKind::Int;
    schema.category = category;
    schema.unit = unit;
    schema.defaultValue = defaultValue;
    schema.minValue = minValue;
    schema.maxValue = maxValue;
    schema.singleStep = step;
    return schema;
}

ParamSchema doubleParam(const QString& key, const QString& label, ParamCategory category,
                        const QString& unit, double defaultValue, double minValue,
                        double maxValue, double step = 0.0)
{
    ParamSchema schema;
    schema.key = key;
    schema.label = label;
    schema.kind = ParamKind::Double;
    schema.category = category;
    schema.unit = unit;
    schema.defaultValue = defaultValue;
    schema.minValue = minValue;
    schema.maxValue = maxValue;
    schema.singleStep = step;
    return schema;
}

ParamSchema boolParam(const QString& key, const QString& label, bool defaultValue)
{
    ParamSchema schema;
    schema.key = key;
    schema.label = label;
    schema.kind = ParamKind::Bool;
    schema.category = ParamCategory::Flow;
    schema.defaultValue = defaultValue;
    return schema;
}

ParamSchema enumParam(const QString& key, const QString& label, ParamCategory category,
                      const QStringList& values, const QStringList& labels,
                      const QString& defaultValue)
{
    ParamSchema schema;
    schema.key = key;
    schema.label = label;
    schema.kind = ParamKind::Enum;
    schema.category = category;
    schema.enumValues = values;
    schema.enumLabels = labels;
    schema.defaultValue = defaultValue;
    return schema;
}

ParamSchema refParam(const QString& key, const QString& label, ParamKind kind, int defaultValue)
{
    ParamSchema schema;
    schema.key = key;
    schema.label = label;
    schema.kind = kind;
    schema.category = ParamCategory::Material;
    schema.defaultValue = defaultValue;
    return schema;
}

QVector<ProcessTypeDefinition> buildBuiltinTypes()
{
    QVector<ProcessTypeDefinition> types;

    ProcessTypeDefinition substrate;
    substrate.typeId = QStringLiteral("substrate.setup");
    substrate.legacyType = 0;
    substrate.family = QStringLiteral("晶圆设置");
    substrate.defaultName = QStringLiteral("设置基底材料");
    substrate.params = {
        refParam(QStringLiteral("material"), QStringLiteral("基底材料"),
                 ParamKind::MaterialRef, 1),
        intParam(QStringLiteral("thickness"), QStringLiteral("基底厚度"),
                 ParamCategory::Geometry, QStringLiteral("nm"), 300, 50, 800, 50),
    };
    types.push_back(substrate);

    const auto addGroup = [&types](const QString& typeId, int legacyType,
                                   const QString& name) {
        ProcessTypeDefinition group;
        group.typeId = typeId;
        group.legacyType = legacyType;
        group.family = name;
        group.defaultName = name;
        group.isGroup = true;
        types.push_back(group);
    };
    const auto addPlaceholder = [&types](const QString& typeId, const QString& parentTypeId,
                                         int legacyType, const QString& family,
                                         const QString& name) {
        ProcessTypeDefinition placeholder;
        placeholder.typeId = typeId;
        placeholder.legacyType = legacyType;
        placeholder.family = family;
        placeholder.defaultName = name;
        placeholder.parentTypeId = parentTypeId;
        placeholder.available = false;
        types.push_back(placeholder);
    };
    const auto depositionParams = [] {
        return QVector<ParamSchema>{
            refParam(QStringLiteral("material"), QStringLiteral("沉积材料"),
                     ParamKind::MaterialRef, 2),
            intParam(QStringLiteral("thickness"), QStringLiteral("膜厚"),
                     ParamCategory::Geometry, QStringLiteral("nm"), 150, 50, 400, 50),
            boolParam(QStringLiteral("strip"),
                      QStringLiteral("沉积前自动去除残余光刻胶"), true),
        };
    };
    const auto etchParams = [](bool tapered) {
        QVector<ParamSchema> params{
            refParam(QStringLiteral("target"), QStringLiteral("目标材料"),
                     ParamKind::MaterialRef, 2),
            refParam(QStringLiteral("resist"), QStringLiteral("掩膜光刻胶"),
                     ParamKind::ResistRef, 3),
            intParam(QStringLiteral("depth"), QStringLiteral("刻蚀深度"),
                     ParamCategory::Geometry, QStringLiteral("nm"), 150, 50, 500, 50),
        };
        if (tapered) {
            params.push_back(doubleParam(QStringLiteral("sidewallAngle"),
                                         QStringLiteral("刻蚀侧壁角"),
                                         ParamCategory::Geometry, QStringLiteral("deg"),
                                         82.0, 60.0, 89.5, 0.5));
        }
        params += {
            intParam(QStringLiteral("resistLoss"), QStringLiteral("掩膜损耗"),
                     ParamCategory::Physics, QStringLiteral("voxel"), 1, 0, 20, 1),
            doubleParam(QStringLiteral("depthNonuniformity"), QStringLiteral("深度非均匀性"),
                        ParamCategory::Physics, QStringLiteral("%"), 8.0, 0.0, 30.0, 1.0),
            doubleParam(QStringLiteral("sidewallRoughness"), QStringLiteral("侧壁粗糙度"),
                        ParamCategory::Geometry, QStringLiteral("nm"), 25.0, 0.0, 100.0, 5.0),
        };
        return params;
    };

    addGroup(QStringLiteral("deposition"), 1, QStringLiteral("Deposition（沉积）"));
    const auto addDeposit = [&types, &depositionParams](const QString& typeId,
                                                        const QString& name) {
        ProcessTypeDefinition type;
        type.typeId = typeId;
        type.legacyType = 1;
        type.family = QStringLiteral("Deposition（沉积）");
        type.defaultName = name;
        type.parentTypeId = QStringLiteral("deposition");
        type.params = depositionParams();
        types.push_back(type);
    };
    addDeposit(QStringLiteral("deposition.conformal"),
               QStringLiteral("Conformal Deposit（共形沉积）"));
    addDeposit(QStringLiteral("deposition.planar"),
               QStringLiteral("Planar Deposit（平面沉积）"));

    // Smoothing Deposit：共形沉积 + 表面平滑（降低粗糙度）
    {
        ProcessTypeDefinition type;
        type.typeId = QStringLiteral("deposition.smoothing");
        type.available = false;
        type.legacyType = 1;
        type.family = QStringLiteral("Deposition（沉积）");
        type.defaultName = QStringLiteral("Smoothing Deposit（平滑沉积）");
        type.parentTypeId = QStringLiteral("deposition");
        type.params = depositionParams();
        type.params.push_back(doubleParam(QStringLiteral("smoothingFactor"),
                                          QStringLiteral("平滑系数"),
                                          ParamCategory::Geometry, QStringLiteral("%"),
                                          50.0, 0.0, 100.0, 5.0));
        types.push_back(type);
    }

    // Straight Deposit：垂直方向沉积（仅水平表面增厚，侧壁不包覆）
    {
        ProcessTypeDefinition type;
        type.typeId = QStringLiteral("deposition.straight");
        type.available = false;
        type.legacyType = 1;
        type.family = QStringLiteral("Deposition（沉积）");
        type.defaultName = QStringLiteral("Straight Deposit（垂直沉积）");
        type.parentTypeId = QStringLiteral("deposition");
        type.params = depositionParams();
        types.push_back(type);
    }

    // Visibility Deposit：视见性沉积（仅可见表面沉积，沟槽底部/侧壁无沉积）
    {
        ProcessTypeDefinition type;
        type.typeId = QStringLiteral("deposition.visibility");
        type.available = false;
        type.legacyType = 1;
        type.family = QStringLiteral("Deposition（沉积）");
        type.defaultName = QStringLiteral("Visibility Deposit（可见度沉积）");
        type.parentTypeId = QStringLiteral("deposition");
        type.params = depositionParams();
        type.params.push_back(doubleParam(QStringLiteral("aspectRatio"),
                                          QStringLiteral("深宽比极限"),
                                          ParamCategory::Geometry, QStringLiteral(""),
                                          3.0, 1.0, 10.0, 0.5));
        types.push_back(type);
    }

    ProcessTypeDefinition coat;
    coat.typeId = QStringLiteral("coat");
    coat.legacyType = 2;
    coat.family = QStringLiteral("Deposition（沉积）");
    coat.defaultName = QStringLiteral("Resist Coat（涂光刻胶）");
    coat.parentTypeId = QStringLiteral("deposition");
    coat.params = {
        refParam(QStringLiteral("material"), QStringLiteral("光刻胶材料"),
                 ParamKind::ResistRef, 3),
        intParam(QStringLiteral("thickness"), QStringLiteral("胶厚"),
                 ParamCategory::Geometry, QStringLiteral("nm"), 200, 50, 400, 50),
    };
    types.push_back(coat);

    addGroup(QStringLiteral("lithography"), 3, QStringLiteral("Lithography（光刻）"));
    ProcessTypeDefinition exposure;
    exposure.typeId = QStringLiteral("exposure");
    exposure.legacyType = 3;
    exposure.family = QStringLiteral("Lithography（光刻）");
    exposure.defaultName = QStringLiteral("Exposure（曝光）");
    exposure.parentTypeId = QStringLiteral("lithography");
    exposure.variantKey = QStringLiteral("imaging");
    exposure.branches = {
        {QStringLiteral("mockTemplate"), QStringLiteral("参数化模板（Mock）"), true},
        {QStringLiteral("rcwa"), QStringLiteral("RCWA + 简化阈值显影"), true},
    };
    {
        ParamSchema imaging = enumParam(QStringLiteral("imaging"), QStringLiteral("成像模型"),
                                        ParamCategory::Physics,
                                        {QStringLiteral("mockTemplate"), QStringLiteral("rcwa")},
                                        {QStringLiteral("参数化模板（Mock）"),
                                         QStringLiteral("RCWA + 简化阈值显影")},
                                        QStringLiteral("mockTemplate"));
        ParamSchema pattern;
        pattern.key = QStringLiteral("pattern");
        pattern.label = QStringLiteral("掩膜图形");
        pattern.kind = ParamKind::MaskPattern;
        pattern.category = ParamCategory::Mask;
        pattern.defaultValue = 0;
        pattern.enumValues = {QStringLiteral("0"), QStringLiteral("1"), QStringLiteral("2")};
        pattern.enumLabels = {QStringLiteral("线 / 空阵列"), QStringLiteral("接触孔阵列"),
                              QStringLiteral("十字开口")};

        exposure.params = {
            imaging,
            refParam(QStringLiteral("resist"), QStringLiteral("光刻胶"),
                     ParamKind::ResistRef, 3),
            enumParam(QStringLiteral("source"), QStringLiteral("光源（Mock 仅记录）"),
                      ParamCategory::Physics,
                      {QStringLiteral("g-line"), QStringLiteral("i-line"),
                       QStringLiteral("KrF"), QStringLiteral("ArF"), QStringLiteral("EUV")},
                      {QStringLiteral("g-line"), QStringLiteral("i-line"),
                       QStringLiteral("KrF"), QStringLiteral("ArF"), QStringLiteral("EUV")},
                      QStringLiteral("KrF")),
            doubleParam(QStringLiteral("wavelength"), QStringLiteral("波长（Mock 仅记录）"),
                        ParamCategory::Physics, QStringLiteral("nm"), 248.0, 1.0, 1000.0, 1.0),
            doubleParam(QStringLiteral("dose"), QStringLiteral("曝光剂量（Mock 仅记录）"),
                        ParamCategory::Physics, QStringLiteral("mJ/cm2"), 25.0, 0.1, 1000.0, 1.0),
            doubleParam(QStringLiteral("sidewallAngle"), QStringLiteral("胶侧壁角"),
                        ParamCategory::Geometry, QStringLiteral("deg"), 85.0, 60.0, 89.5, 0.5),
            doubleParam(QStringLiteral("edgeRoughness"), QStringLiteral("线边粗糙度"),
                        ParamCategory::Geometry, QStringLiteral("nm"), 25.0, 0.0, 100.0, 5.0),
            pattern,
            intParam(QStringLiteral("pitch"), QStringLiteral("节距"),
                     ParamCategory::Geometry, QStringLiteral("nm"), 400, 50, 800, 50),
            intParam(QStringLiteral("opening"), QStringLiteral("开口"),
                     ParamCategory::Geometry, QStringLiteral("nm"), 200, 50, 750, 50),
            // —— P1：掩膜几何与边缘噪声（默认值 = 旧行为）——
            doubleParam(QStringLiteral("bias"), QStringLiteral("尺寸偏差"),
                        ParamCategory::Mask, QStringLiteral("nm"), 0.0, -100.0, 100.0, 5.0),
            doubleParam(QStringLiteral("maskShiftX"), QStringLiteral("掩膜位移 X"),
                        ParamCategory::Mask, QStringLiteral("nm"), 0.0, -200.0, 200.0, 5.0),
            doubleParam(QStringLiteral("maskShiftY"), QStringLiteral("掩膜位移 Y"),
                        ParamCategory::Mask, QStringLiteral("nm"), 0.0, -200.0, 200.0, 5.0),
            enumParam(QStringLiteral("noiseType"), QStringLiteral("边缘噪声类型"),
                      ParamCategory::Physics,
                      {QStringLiteral("spatial"), QStringLiteral("white")},
                      {QStringLiteral("空间相关"), QStringLiteral("白噪声")},
                      QStringLiteral("spatial")),
            doubleParam(QStringLiteral("corrLength"), QStringLiteral("噪声相关长度"),
                        ParamCategory::Physics, QStringLiteral("nm"), 0.0, 0.0, 500.0, 5.0),
            intParam(QStringLiteral("noiseSeed"), QStringLiteral("噪声种子"),
                     ParamCategory::Physics, QString(), 0, 0, 9999, 1),
        };
        auto threshold = doubleParam(QStringLiteral("developmentThreshold"), QStringLiteral("正胶清胶阈值（简化）"),
                                     ParamCategory::Physics, QStringLiteral("mJ/cm2"), 12.5, .01, 10000., .5);
        threshold.visibleWhen = QStringLiteral("imaging==rcwa");
        exposure.params.push_back(threshold);
        for (auto& schema : exposure.params) {
            if (QStringList{"sidewallAngle", "edgeRoughness", "noiseType", "corrLength", "noiseSeed"}.contains(schema.key))
                schema.visibleWhen = QStringLiteral("imaging==mockTemplate");
        }
    }
    types.push_back(exposure);

    // Etch（刻蚀）族，对齐 Coventor vlib：Basic / Straight / Taper 已接 Mock 求解器
    // （共用同一参数 schema，仅轮廓模式默认值不同）；Profile / Sweep / Crystal /
    // Multi 为 P3 预留（available=false）。
    const auto buildEtchParams = [](const QString& defaultProfile) {
        ParamSchema profile = enumParam(QStringLiteral("profile"), QStringLiteral("轮廓模式"),
                                        ParamCategory::Physics,
                                        {QStringLiteral("straight"), QStringLiteral("taper")},
                                        {QStringLiteral("直壁"), QStringLiteral("锥形侧壁")},
                                        defaultProfile);
        ParamSchema sidewall = doubleParam(QStringLiteral("sidewallAngle"),
                                           QStringLiteral("刻蚀侧壁角"),
                                           ParamCategory::Geometry, QStringLiteral("deg"),
                                           82.0, 60.0, 89.5, 0.5);
        sidewall.visibleWhen = QStringLiteral("profile==taper");
        return QVector<ParamSchema>{
            profile,
            refParam(QStringLiteral("target"), QStringLiteral("目标材料"),
                     ParamKind::MaterialRef, 2),
            refParam(QStringLiteral("resist"), QStringLiteral("掩膜光刻胶"),
                     ParamKind::ResistRef, 3),
            intParam(QStringLiteral("depth"), QStringLiteral("刻蚀深度"),
                     ParamCategory::Geometry, QStringLiteral("nm"), 150, 50, 500, 50),
            sidewall,
            intParam(QStringLiteral("resistLoss"), QStringLiteral("掩膜损耗"),
                     ParamCategory::Physics, QStringLiteral("voxel"), 1, 0, 20, 1),
            doubleParam(QStringLiteral("depthNonuniformity"), QStringLiteral("深度非均匀性"),
                        ParamCategory::Physics, QStringLiteral("%"), 8.0, 0.0, 30.0, 1.0),
            doubleParam(QStringLiteral("sidewallRoughness"), QStringLiteral("侧壁粗糙度"),
                        ParamCategory::Geometry, QStringLiteral("nm"), 25.0, 0.0, 100.0, 5.0),
        };
    };
    addGroup(QStringLiteral("etch"), 4, QStringLiteral("Etch（刻蚀）"));
    const auto addEtch = [&types, &buildEtchParams](const QString& typeId,
                                                    const QString& name,
                                                    const QString& defaultProfile,
                                                    bool withVariant) {
        ProcessTypeDefinition type;
        type.typeId = typeId;
        type.legacyType = 4;
        type.family = QStringLiteral("Etch（刻蚀）");
        type.defaultName = name;
        type.parentTypeId = QStringLiteral("etch");
        if (withVariant) {
            type.variantKey = QStringLiteral("profile");
            type.branches = {
                {QStringLiteral("straight"), QStringLiteral("直壁"), true},
                {QStringLiteral("taper"), QStringLiteral("锥形侧壁"), true},
            };
        }
        type.params = buildEtchParams(defaultProfile);
        types.push_back(type);
    };
    // "etch" 保留为旧工程/旧库的兼容 typeId：group 解析的默认子工艺（见 resolveTypeId）。
    addEtch(QStringLiteral("etch.basic"), QStringLiteral("Basic Etch（基础刻蚀）"),
            QStringLiteral("taper"), true);
    addEtch(QStringLiteral("etch.straight"), QStringLiteral("Straight Etch（直壁刻蚀）"),
            QStringLiteral("straight"), false);
    addEtch(QStringLiteral("etch.taper"), QStringLiteral("Taper Etch（锥形刻蚀）"),
            QStringLiteral("taper"), false);

    // Profile Etch：高精度轮廓刻蚀（更低粗糙度、更陡侧壁）
    {
        ProcessTypeDefinition type;
        type.typeId = QStringLiteral("etch.profile");
        type.available = false;
        type.legacyType = 4;
        type.family = QStringLiteral("Etch（刻蚀）");
        type.defaultName = QStringLiteral("Profile Etch（轮廓刻蚀）");
        type.parentTypeId = QStringLiteral("etch");
        type.params = buildEtchParams(QStringLiteral("straight"));
        types.push_back(type);
    }

    // Profile Sweep：轮廓扫描刻蚀（时间分步法，逐层扫描）
    {
        ProcessTypeDefinition type;
        type.typeId = QStringLiteral("etch.sweep");
        type.available = false;
        type.legacyType = 4;
        type.family = QStringLiteral("Etch（刻蚀）");
        type.defaultName = QStringLiteral("Profile Sweep（轮廓扫描）");
        type.parentTypeId = QStringLiteral("etch");
        type.params = buildEtchParams(QStringLiteral("straight"));
        type.params.push_back(intParam(QStringLiteral("stepCount"),
                                       QStringLiteral("分步次数"),
                                       ParamCategory::Flow, QString(),
                                       5, 1, 20, 1));
        types.push_back(type);
    }

    // Crystal Etch：晶向刻蚀（各向异性，依赖晶向的刻蚀速率）
    {
        ProcessTypeDefinition type;
        type.typeId = QStringLiteral("etch.crystal");
        type.available = false;
        type.legacyType = 4;
        type.family = QStringLiteral("Etch（刻蚀）");
        type.defaultName = QStringLiteral("Crystal Etch（晶向刻蚀）");
        type.parentTypeId = QStringLiteral("etch");
        type.params = buildEtchParams(QStringLiteral("taper"));
        type.params.push_back(enumParam(QStringLiteral("crystalOrientation"),
                                        QStringLiteral("晶向"),
                                        ParamCategory::Physics,
                                        {QStringLiteral("100"), QStringLiteral("110"),
                                         QStringLiteral("111")},
                                        {QStringLiteral("(100)"), QStringLiteral("(110)"),
                                         QStringLiteral("(111)")},
                                        QStringLiteral("100")));
        types.push_back(type);
    }

    // Multi Etch：多步刻蚀（重复刻蚀-钝化循环，深槽刻蚀）
    {
        ProcessTypeDefinition type;
        type.typeId = QStringLiteral("etch.multi");
        type.available = false;
        type.legacyType = 4;
        type.family = QStringLiteral("Etch（刻蚀）");
        type.defaultName = QStringLiteral("Multi Etch（多步刻蚀）");
        type.parentTypeId = QStringLiteral("etch");
        type.params = buildEtchParams(QStringLiteral("straight"));
        type.params.push_back(intParam(QStringLiteral("cycleCount"),
                                       QStringLiteral("刻蚀循环次数"),
                                       ParamCategory::Flow, QString(),
                                       3, 1, 10, 1));
        type.params.push_back(doubleParam(QStringLiteral("passivationThickness"),
                                          QStringLiteral("钝化层厚度"),
                                          ParamCategory::Geometry, QStringLiteral("nm"),
                                          10.0, 0.0, 50.0, 5.0));
        types.push_back(type);
    }

    // CMP（化学机械抛光）采用“父工艺 -> 独立子工艺”结构，对齐 Coventor vlib 的
    // CMP / Reference CMP / Stopping CMP 命名。两种停止机制不再共享一个下拉框和
    // 参数全集，避免把只适用于某一机制的参数暴露给另一种机制。
    // 注意：typeId 仍为 planarization*，是工程 JSON 的稳定键，只改显示名与族名。
    ProcessTypeDefinition planarization;
    planarization.typeId = QStringLiteral("planarization");
    planarization.legacyType = 5;
    planarization.family = QStringLiteral("CMP（化学机械抛光）");
    planarization.defaultName = QStringLiteral("CMP（化学机械抛光）");
    planarization.isGroup = true;
    types.push_back(planarization);

    ProcessTypeDefinition planarizationReference;
    planarizationReference.typeId = QStringLiteral("planarization.reference");
    planarizationReference.legacyType = 5;
    planarizationReference.family = QStringLiteral("CMP（化学机械抛光）");
    planarizationReference.defaultName = QStringLiteral("Reference CMP（参考面停止）");
    planarizationReference.parentTypeId = planarization.typeId;
    planarizationReference.params = {
        intParam(QStringLiteral("overPolish"), QStringLiteral("过抛深度"),
                 ParamCategory::Geometry, QStringLiteral("nm"), 0, 0, 500, 50),
        doubleParam(QStringLiteral("dishing"), QStringLiteral("碟形凹陷"),
                    ParamCategory::Geometry, QStringLiteral("nm"), 0.0, 0.0, 200.0, 5.0),
    };
    types.push_back(planarizationReference);

    ProcessTypeDefinition planarizationStopping;
    planarizationStopping.typeId = QStringLiteral("planarization.stopping");
    planarizationStopping.legacyType = 5;
    planarizationStopping.family = QStringLiteral("CMP（化学机械抛光）");
    planarizationStopping.defaultName = QStringLiteral("Stopping CMP（停止层抛光）");
    planarizationStopping.parentTypeId = planarization.typeId;
    planarizationStopping.params = {
        refParam(QStringLiteral("stopMaterial"), QStringLiteral("停止层材料"),
                 ParamKind::MaterialRef, 2),
        intParam(QStringLiteral("overPolish"), QStringLiteral("过抛深度"),
                 ParamCategory::Geometry, QStringLiteral("nm"), 0, 0, 500, 50),
        doubleParam(QStringLiteral("dishing"), QStringLiteral("碟形凹陷"),
                    ParamCategory::Geometry, QStringLiteral("nm"), 0.0, 0.0, 200.0, 5.0),
    };
    types.push_back(planarizationStopping);

    // Doping（掺杂）族：对齐 Coventor vlib 的 Doping / Implant / Diffusion。
    // 两个子工艺均标注 "Requires Advanced Modeling"，当前求解器未接入
    // （available=false），仅在库中作为分层占位展示，配置树中置灰显示。
    addGroup(QStringLiteral("doping"), 6, QStringLiteral("Doping（掺杂）"));

    ProcessTypeDefinition implant;
    implant.typeId = QStringLiteral("doping.implant");
    implant.legacyType = 6;
    implant.family = QStringLiteral("Doping（掺杂）");
    implant.defaultName = QStringLiteral("Implant（离子注入）");
    implant.parentTypeId = QStringLiteral("doping");
    implant.available = false;
    implant.params = {
        enumParam(QStringLiteral("dopantType"), QStringLiteral("掺杂类型"),
                  ParamCategory::Doping,
                  {QStringLiteral("n"), QStringLiteral("p")},
                  {QStringLiteral("n型"), QStringLiteral("p型")},
                  QStringLiteral("p")),
        enumParam(QStringLiteral("species"), QStringLiteral("掺杂剂"),
                  ParamCategory::Doping,
                  {QStringLiteral("B"), QStringLiteral("P"),
                   QStringLiteral("As"), QStringLiteral("Sb")},
                  {QStringLiteral("硼 B"), QStringLiteral("磷 P"),
                   QStringLiteral("砷 As"), QStringLiteral("锑 Sb")},
                  QStringLiteral("B")),
        doubleParam(QStringLiteral("energy"), QStringLiteral("注入能量"),
                    ParamCategory::Physics, QStringLiteral("keV"),
                    50.0, 1.0, 1000.0, 5.0),
        doubleParam(QStringLiteral("dose"), QStringLiteral("注入剂量"),
                    ParamCategory::Doping, QStringLiteral("/cm²"),
                    1e15, 1e11, 1e17, 1e12),
        doubleParam(QStringLiteral("tiltAngle"), QStringLiteral("注入倾角"),
                    ParamCategory::Physics, QStringLiteral("deg"),
                    7.0, 0.0, 45.0, 0.5),
        doubleParam(QStringLiteral("rotationAngle"), QStringLiteral("旋转角"),
                    ParamCategory::Physics, QStringLiteral("deg"),
                    0.0, 0.0, 360.0, 15.0),
        refParam(QStringLiteral("mask"), QStringLiteral("掩膜材料"),
                 ParamKind::MaterialRef, 2),
    };
    types.push_back(implant);

    ProcessTypeDefinition diffusion;
    diffusion.typeId = QStringLiteral("doping.diffusion");
    diffusion.legacyType = 6;
    diffusion.family = QStringLiteral("Doping（掺杂）");
    diffusion.defaultName = QStringLiteral("Diffusion（热扩散）");
    diffusion.parentTypeId = QStringLiteral("doping");
    diffusion.available = false;
    diffusion.params = {
        enumParam(QStringLiteral("dopantType"), QStringLiteral("掺杂类型"),
                  ParamCategory::Doping,
                  {QStringLiteral("n"), QStringLiteral("p")},
                  {QStringLiteral("n型"), QStringLiteral("p型")},
                  QStringLiteral("p")),
        enumParam(QStringLiteral("species"), QStringLiteral("掺杂剂"),
                  ParamCategory::Doping,
                  {QStringLiteral("B"), QStringLiteral("P"),
                   QStringLiteral("As"), QStringLiteral("Sb")},
                  {QStringLiteral("硼 B"), QStringLiteral("磷 P"),
                   QStringLiteral("砷 As"), QStringLiteral("锑 Sb")},
                  QStringLiteral("B")),
        doubleParam(QStringLiteral("temperature"), QStringLiteral("扩散温度"),
                    ParamCategory::Physics, QStringLiteral("°C"),
                    1000.0, 600.0, 1200.0, 10.0),
        doubleParam(QStringLiteral("time"), QStringLiteral("扩散时间"),
                    ParamCategory::Physics, QStringLiteral("min"),
                    30.0, 1.0, 300.0, 5.0),
        doubleParam(QStringLiteral("surfaceConc"), QStringLiteral("表面浓度"),
                    ParamCategory::Doping, QStringLiteral("/cm³"),
                    1e20, 1e18, 1e21, 1e18),
        doubleParam(QStringLiteral("junctionDepth"), QStringLiteral("结深"),
                    ParamCategory::Geometry, QStringLiteral("nm"),
                    500.0, 10.0, 5000.0, 50.0),
    };
    types.push_back(diffusion);

    return types;
}

} // namespace

ProcessLibrary::ProcessLibrary()
{
    resetToBuiltins();
}

const QVector<ProcessTypeDefinition>& ProcessLibrary::builtinTypes()
{
    static const QVector<ProcessTypeDefinition> types = buildBuiltinTypes();
    return types;
}

const ProcessTypeDefinition* ProcessLibrary::findType(const QString& typeId)
{
    for (const ProcessTypeDefinition& type : builtinTypes())
        if (type.typeId == typeId) return &type;
    return nullptr;
}

QString ProcessLibrary::typeIdForLegacy(int legacyType)
{
    for (const ProcessTypeDefinition& type : builtinTypes())
        if (!type.isGroup && type.legacyType == legacyType) return type.typeId;
    return {};
}

int ProcessLibrary::legacyTypeFor(const QString& typeId)
{
    const ProcessTypeDefinition* type = findType(typeId);
    return type ? type->legacyType : -1;
}

QString ProcessLibrary::resolveTypeId(const QString& typeId, const QVariantMap& parameters)
{
    const ProcessTypeDefinition* type = findType(typeId);
    if (!type || !type->isGroup) return typeId;
    if (typeId == QStringLiteral("deposition"))
        return parameters.value(QStringLiteral("mode")).toString() == QStringLiteral("planarizing")
            ? QStringLiteral("deposition.planar") : QStringLiteral("deposition.conformal");
    if (typeId == QStringLiteral("planarization")) {
        return parameters.value(QStringLiteral("stop")).toString()
                == QStringLiteral("onMaterial")
            ? QStringLiteral("planarization.stopping")
            : QStringLiteral("planarization.reference");
    }
    // 其它父工艺：解析到其首个可实例化子工艺（稳定默认分支）。
    for (const ProcessTypeDefinition& candidate : builtinTypes()) {
        if (candidate.isGroup || !candidate.available) continue;
        if (candidate.parentTypeId == typeId) return candidate.typeId;
    }
    // 无实例化子工艺的预留族（如 Doping）：原样返回，由调用方判空。
    return typeId;
}

QVariantMap ProcessLibrary::defaultParametersForType(const QString& typeId)
{
    QVariantMap parameters;
    const ProcessTypeDefinition* type = findType(typeId);
    if (!type) return parameters;
    if (type->isGroup) {
        const QString resolved = resolveTypeId(typeId, {});
        if (resolved == typeId) return parameters; // 预留族无默认子工艺
        return defaultParametersForType(resolved);
    }
    for (const ParamSchema& schema : type->params)
        parameters.insert(schema.key, schema.defaultValue);
    return parameters;
}

bool ProcessLibrary::validateExecution(const QString& typeId, const QVariantMap& parameters,
                                       QString* error)
{
    const auto* type = findType(resolveTypeId(typeId, parameters));
    if (!type || type->isGroup || !type->available) {
        if (error) *error = QStringLiteral("工艺“%1”尚未实现求解器，无法仿真。")
                                .arg(type ? type->defaultName : typeId);
        return false;
    }
    if (!type->variantKey.isEmpty()) {
        const auto defaults = defaultParametersForType(type->typeId);
        const QString value = parameters.value(type->variantKey,
                                                defaults.value(type->variantKey)).toString();
        for (const auto& branch : type->branches) {
            if (branch.value != value) continue;
            if (branch.live) return true;
            if (error) *error = QStringLiteral("工艺“%1”的“%2”模型尚未接入，无法仿真。")
                                    .arg(type->defaultName, branch.label);
            return false;
        }
        if (error) *error = QStringLiteral("工艺“%1”的模型“%2”无效。")
                                .arg(type->defaultName, value);
        return false;
    }
    return true;
}

const ProcessEntry* ProcessLibrary::findEntry(const QString& entryId) const
{
    for (const ProcessEntry& entry : m_entries)
        if (entry.entryId == entryId) return &entry;
    return nullptr;
}

ProcessEntry ProcessLibrary::makeEntryFromType(const QString& typeId,
                                               const QSet<QString>& reservedIds) const
{
    ProcessEntry entry;
    const ProcessTypeDefinition* type = findType(typeId);
    if (!type || type->isGroup || !type->available) return entry;
    entry.typeId = typeId;
    entry.displayName = type->defaultName;
    entry.builtin = false;
    int suffix = 2;
    QString candidate;
    do {
        candidate = QStringLiteral("%1.custom-%2").arg(typeId).arg(suffix++);
    } while (findEntry(candidate) || reservedIds.contains(candidate));
    entry.entryId = candidate;
    return entry;
}

void ProcessLibrary::resetToBuiltins()
{
    m_entries.clear();
    for (const ProcessTypeDefinition& type : builtinTypes()) {
        if (type.isGroup) continue;
        ProcessEntry entry;
        entry.entryId = type.typeId;
        entry.typeId = type.typeId;
        entry.displayName = type.defaultName;
        entry.enabled = true;
        entry.builtin = true;
        m_entries.push_back(entry);
    }
}

bool ProcessLibrary::setEntries(const QVector<ProcessEntry>& entries, QString* error)
{
    QSet<QString> ids;
    bool hasEnabled = false;
    for (const ProcessEntry& entry : entries) {
        if (entry.entryId.isEmpty() || entry.typeId.isEmpty() || entry.displayName.trimmed().isEmpty()) {
            if (error) *error = QStringLiteral("工艺项缺少 ID、类型或显示名称。");
            return false;
        }
        const ProcessTypeDefinition* type = findType(entry.typeId);
        if (!type || type->isGroup) {
            if (error) *error = QStringLiteral("工艺项“%1”引用了不可实例化的工艺类型“%2”。")
                                    .arg(entry.displayName, entry.typeId);
            return false;
        }
        if (ids.contains(entry.entryId)) {
            if (error) *error = QStringLiteral("工艺项 ID“%1”重复。").arg(entry.entryId);
            return false;
        }
        ids.insert(entry.entryId);
        if (entry.enabled) hasEnabled = true;
    }
    if (entries.isEmpty() || !hasEnabled) {
        if (error) *error = QStringLiteral("至少需要启用一个工艺项。");
        return false;
    }
    m_entries = entries;
    return true;
}

QVariantMap ProcessLibrary::effectiveParameters(const ProcessEntry& entry) const
{
    QVariantMap parameters = defaultParametersForType(entry.typeId);
    for (auto it = entry.presetParameters.constBegin(); it != entry.presetParameters.constEnd(); ++it)
        parameters.insert(it.key(), it.value());
    return parameters;
}

void ProcessLibrary::load(QSettings& settings)
{
    resetToBuiltins();

    settings.beginGroup(QStringLiteral("processLibrary/v2/entries"));
    const QStringList entryIds = settings.childGroups();
    settings.endGroup();

    if (!entryIds.isEmpty()) {
        QVector<ProcessEntry> loaded;
        bool migratedPlanarization = false;
        for (const QString& entryId : entryIds) {
            settings.beginGroup(QStringLiteral("processLibrary/v2/entries/%1").arg(entryId));
            ProcessEntry entry;
            entry.entryId = entryId;
            entry.typeId = settings.value(QStringLiteral("typeId")).toString();
            entry.displayName = settings.value(QStringLiteral("name")).toString();
            entry.enabled = settings.value(QStringLiteral("enabled"), true).toBool();
            entry.builtin = settings.value(QStringLiteral("builtin"), true).toBool();
            settings.beginGroup(QStringLiteral("params"));
            for (const QString& key : settings.childKeys())
                entry.presetParameters.insert(key, settings.value(key));
            settings.endGroup();
            settings.endGroup();

            // v2 早期版本只有一个 planarization 类型。按旧 stop 参数迁移到
            // 独立子工艺，并清除已不再属于新 schema 的变体键。
            const QString previousTypeId = entry.typeId;
            entry.typeId = resolveTypeId(previousTypeId, entry.presetParameters);
            if (entry.typeId != previousTypeId) {
                migratedPlanarization = migratedPlanarization
                    || previousTypeId == QStringLiteral("planarization");
                entry.presetParameters.remove(QStringLiteral("stop"));
                if (entry.typeId == QStringLiteral("planarization.reference"))
                    entry.presetParameters.remove(QStringLiteral("stopMaterial"));
                if (entry.entryId == previousTypeId) entry.entryId = entry.typeId;
            }
            if (findType(entry.typeId) && !entry.displayName.trimmed().isEmpty())
                loaded.push_back(entry);
        }
        if (migratedPlanarization) {
            // 旧库只有一个平坦化条目；拆分后补齐另一个内置子工艺。
            for (const QString& typeId : {QStringLiteral("planarization.reference"),
                                          QStringLiteral("planarization.stopping")}) {
                bool present = false;
                for (const ProcessEntry& entry : loaded)
                    present = present || entry.typeId == typeId;
                if (present) continue;
                const ProcessTypeDefinition* type = findType(typeId);
                ProcessEntry entry;
                entry.entryId = typeId;
                entry.typeId = typeId;
                entry.displayName = type->defaultName;
                entry.builtin = true;
                loaded.push_back(entry);
            }
        }
        // 版本升级后新登记的内置子工艺（如 Etch 族 Straight/Taper）自动补齐为默认
        // 条目；用户已存的条目（改名/停用/预设覆盖）一律保留不动。
        for (const ProcessTypeDefinition& type : builtinTypes()) {
            if (type.isGroup) continue;
            bool present = false;
            for (const ProcessEntry& entry : loaded)
                present = present || entry.typeId == type.typeId;
            if (present) continue;
            ProcessEntry entry;
            entry.entryId = type.typeId;
            entry.typeId = type.typeId;
            entry.displayName = type.defaultName;
            entry.enabled = true;
            entry.builtin = true;
            loaded.push_back(entry);
        }
        QString error;
        if (setEntries(loaded, &error)) return;
        // 配置整体无效时回退内置，避免调色板为空。
    }

    // v1 迁移：processLibrary/<legacyInt>/name|enabled。
    resetToBuiltins();
    bool migrated = false;
    for (ProcessEntry& entry : m_entries) {
        const int legacyType = legacyTypeFor(entry.typeId);
        // v1 每个 legacyType 只有一项；拆分后仅迁移到默认子工艺。
        if (typeIdForLegacy(legacyType) != entry.typeId) continue;
        const QString prefix = QStringLiteral("processLibrary/%1/").arg(legacyType);
        if (!settings.contains(prefix + QStringLiteral("name"))
            && !settings.contains(prefix + QStringLiteral("enabled"))) {
            continue;
        }
        const QString name =
            settings.value(prefix + QStringLiteral("name"), entry.displayName).toString().trimmed();
        if (!name.isEmpty()) entry.displayName = name;
        entry.enabled = settings.value(prefix + QStringLiteral("enabled"), true).toBool();
        migrated = true;
    }
    if (migrated) {
        bool anyEnabled = false;
        for (const ProcessEntry& entry : m_entries) anyEnabled = anyEnabled || entry.enabled;
        if (!anyEnabled)
            for (ProcessEntry& entry : m_entries) entry.enabled = true;
    }
}

void ProcessLibrary::save(QSettings& settings) const
{
    settings.beginGroup(QStringLiteral("processLibrary"));
    settings.remove(QStringLiteral("v2")); // 清掉已删除条目
    settings.endGroup();

    for (const ProcessEntry& entry : m_entries) {
        const QString prefix =
            QStringLiteral("processLibrary/v2/entries/%1").arg(entry.entryId);
        settings.setValue(prefix + QStringLiteral("/typeId"), entry.typeId);
        settings.setValue(prefix + QStringLiteral("/name"), entry.displayName);
        settings.setValue(prefix + QStringLiteral("/enabled"), entry.enabled);
        settings.setValue(prefix + QStringLiteral("/builtin"), entry.builtin);
        for (auto it = entry.presetParameters.constBegin();
             it != entry.presetParameters.constEnd(); ++it) {
            settings.setValue(prefix + QStringLiteral("/params/") + it.key(), it.value());
        }
    }
}

bool ProcessLibrary::variantVisible(const ParamSchema& schema, const QVariantMap& parameters)
{
    const QString condition = schema.visibleWhen.trimmed();
    if (condition.isEmpty()) return true;
    const int separator = condition.indexOf(QStringLiteral("=="));
    if (separator <= 0) return true;
    const QString key = condition.left(separator).trimmed();
    const QString expected = condition.mid(separator + 2).trimmed();
    return variantValue(key, parameters) == expected;
}

QString ProcessLibrary::basicPropertiesFor(const QString& typeId, const QVariantMap& parameters)
{
    const QString resolvedTypeId = resolveTypeId(typeId, parameters);
    const ProcessTypeDefinition* type = findType(resolvedTypeId);
    if (!type || type->isGroup) return {};
    QVariantMap merged = defaultParametersForType(resolvedTypeId);
    for (auto it = parameters.constBegin(); it != parameters.constEnd(); ++it)
        merged.insert(it.key(), it.value());
    QStringList items;
    for (const ParamSchema& schema : type->params) {
        if (schema.key == type->variantKey) continue;
        if (!variantVisible(schema, merged)) continue;
        const QVariant value = merged.value(schema.key, schema.defaultValue);
        switch (schema.kind) {
        case ParamKind::Int:
            items << QStringLiteral("%1 %2%3")
                         .arg(schema.label)
                         .arg(value.toInt())
                         .arg(schema.unit == QStringLiteral("deg") ? QStringLiteral("°")
                              : schema.unit.isEmpty() ? QString()
                              : QStringLiteral(" ") + schema.unit);
            break;
        case ParamKind::Double:
            items << QStringLiteral("%1 %2%3")
                         .arg(schema.label)
                         .arg(value.toDouble(), 0, 'f', 1)
                         .arg(schema.unit == QStringLiteral("deg") ? QStringLiteral("°")
                              : schema.unit.isEmpty() ? QString()
                              : QStringLiteral(" ") + schema.unit);
            break;
        case ParamKind::Bool:
            if (value.toBool()) items << schema.label;
            break;
        case ParamKind::Enum:
        case ParamKind::MaskPattern: {
            const int index = schema.enumValues.indexOf(value.toString());
            const int fallback = schema.enumValues.indexOf(schema.defaultValue.toString());
            items << QStringLiteral("%1 %2").arg(
                schema.label,
                index >= 0 ? schema.enumLabels.value(index)
                           : schema.enumLabels.value(fallback, value.toString()));
            break;
        }
        case ParamKind::MaterialRef:
        case ParamKind::ResistRef:
            items << QStringLiteral("%1 #%2").arg(schema.label).arg(value.toInt());
            break;
        }
        if (items.size() >= 4) {
            items << QStringLiteral("…");
            break;
        }
    }
    if (items.size() > 2) {
        const int half = (items.size() + 1) / 2;
        return items.mid(0, half).join(QStringLiteral(" · ")) + QStringLiteral("\n")
            + items.mid(half).join(QStringLiteral(" · "));
    }
    return items.join(QStringLiteral(" · "));
}
