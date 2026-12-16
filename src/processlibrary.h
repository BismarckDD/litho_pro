#pragma once

#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantMap>
#include <QVector>

class QSettings;

// 参数语义类别（对应 PROCESS_PROPERTIES_DESIGN.md §2 六类 + 流程层）。
enum class ParamCategory { Flow, Material, Geometry, Doping, Physics, Mask, Analysis };

// 参数取值形态。MaterialRef/ResistRef 分别过滤材料库 / 光刻胶库。
enum class ParamKind { Int, Double, Bool, Enum, MaskPattern, MaterialRef, ResistRef };

struct ParamSchema {
    QString key;                 // 工程 JSON / 节点参数键
    QString label;
    ParamKind kind = ParamKind::Int;
    ParamCategory category = ParamCategory::Geometry;
    QString unit;                // "nm" | "deg" | "%" | "mJ/cm2" | "voxel" | ""
    QVariant defaultValue;
    double minValue = 0.0;
    double maxValue = 0.0;
    double singleStep = 0.0;     // 0 = 控件默认步长
    QStringList enumValues;      // Enum 的稳定取值（字符串）；MaskPattern 为 "0"/"1"/"2"
    QStringList enumLabels;      // 与 enumValues 一一对应的显示名
    QString visibleWhen;         // 形如 "profile==taper"；空 = 恒可见
};

// 子模型变体分支（type 选择器）。live=false 表示 schema 已预留、求解器尚未接入。
struct VariantBranch {
    QString value;
    QString label;
    bool live = true;
};

struct ProcessTypeDefinition {
    QString typeId;
    int legacyType = 0;          // WorkflowStepType 枚举值（兼容工程 JSON v1）
    QString family;              // 调色板分组
    QString defaultName;
    QString parentTypeId;        // 可空；指向不可实例化的父工艺（如 planarization）
    bool isGroup = false;        // 父工艺仅用于层级组织，不生成条目或节点
    bool available = true;       // false = 库中展示的预留项，未接求解器，不可实例化
    QString variantKey;          // 可空；同类型内部的轻量变体选择参数 key
    QVector<VariantBranch> branches;
    QVector<ParamSchema> params;
};

// 工艺项：调色板中的一行 = 类型 + 显示名 + 预设参数覆盖 + 启用状态。
struct ProcessEntry {
    QString entryId;             // 内置条目 entryId == typeId
    QString typeId;
    QString displayName;
    bool enabled = true;
    bool builtin = true;
    QVariantMap presetParameters; // 仅存与 schema 默认值的差异
};

class ProcessLibrary {
public:
    ProcessLibrary();

    static const QVector<ProcessTypeDefinition>& builtinTypes();
    static const ProcessTypeDefinition* findType(const QString& typeId);
    static QString typeIdForLegacy(int legacyType);
    static int legacyTypeFor(const QString& typeId);
    // 父工艺 + 旧参数 -> 具体子工艺；普通类型原样返回。
    static QString resolveTypeId(const QString& typeId, const QVariantMap& parameters);
    static QVariantMap defaultParametersForType(const QString& typeId);
    // 供执行入口统一检查：预留工艺和未接入的变体不能回退到其它算法。
    static bool validateExecution(const QString& typeId, const QVariantMap& parameters,
                                  QString* error = nullptr);

    const QVector<ProcessEntry>& entries() const { return m_entries; }
    const ProcessEntry* findEntry(const QString& entryId) const;
    // reservedIds：尚未入库但已占用的 ID（如配置对话框草稿），避免连续复制撞号。
    ProcessEntry makeEntryFromType(const QString& typeId,
                                   const QSet<QString>& reservedIds = {}) const;
    void resetToBuiltins();
    bool setEntries(const QVector<ProcessEntry>& entries, QString* error = nullptr);
    QVariantMap effectiveParameters(const ProcessEntry& entry) const;

    // QSettings v2 读写；首次读取时自动迁移 v1（processLibrary/<legacyInt>/name|enabled）。
    void load(QSettings& settings);
    void save(QSettings& settings) const;

    static bool variantVisible(const ParamSchema& schema, const QVariantMap& parameters);
    static QString basicPropertiesFor(const QString& typeId, const QVariantMap& parameters);

private:
    QVector<ProcessEntry> m_entries;
};
