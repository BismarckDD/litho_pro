#include "opticalbridge.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <algorithm>
#include <cmath>
#include <limits>

bool OpticalImage::fromJson(const QByteArray& data, OpticalImage* image, QString* error)
{
    const auto fail = [error](const QString& message) { if (error) *error = message; return false; };
    QJsonParseError parse;
    const auto doc = QJsonDocument::fromJson(data, &parse);
    if (!image || parse.error != QJsonParseError::NoError || !doc.isObject())
        return fail(QStringLiteral("光学 worker 返回了无效 JSON。"));
    const auto obj = doc.object();
    if (obj.value("protocol").toInt() != 1) return fail(QStringLiteral("光学协议版本不兼容。"));
    if (!obj.value("ok").toBool()) return fail(obj.value("error").toString(QStringLiteral("光学计算失败。")));
    if (obj.value("engine").toString() != "lithorcwa"
        || obj.value("normalization").toString() != "openframe"
        || !obj.value("dose_applied").isBool() || obj.value("dose_applied").toBool())
        return fail(QStringLiteral("光学结果的引擎或归一化约定不匹配。"));
    OpticalImage result;
    result.parameters = obj.value("parameters").toObject();
    result.periodNm = result.parameters.value("pitch_nm").toDouble();
    if (!std::isfinite(result.periodNm) || result.periodNm <= 0)
        return fail(QStringLiteral("光学结果缺少有效晶圆周期。"));
    const auto readAxis = [](const QJsonValue& value, QVector<double>& axis, int limit) {
        if (!value.isArray() || value.toArray().isEmpty() || value.toArray().size() > limit) return false;
        for (const auto& item : value.toArray()) {
            const double number = item.toDouble(std::numeric_limits<double>::quiet_NaN());
            if (!std::isfinite(number) || (!axis.isEmpty() && number <= axis.last())) return false;
            axis.push_back(number);
        }
        return true;
    };
    if (!readAxis(obj.value("x_nm"), result.xNm, 512) || !readAxis(obj.value("y_nm"), result.yNm, 128))
        return fail(QStringLiteral("光学坐标无效或超出预览尺寸限制。"));
    // Only the worker's centred half-pixel cell is accepted. This also
    // prevents wrong units or a truncated image being periodically tiled.
    for (const auto* axis : {&result.xNm, &result.yNm}) {
        const double step = result.periodNm/axis->size();
        for (int i = 0; i < axis->size(); ++i)
            if (std::abs(axis->at(i)-(-result.periodNm/2+(i+.5)*step)) > 1e-7*result.periodNm)
                return fail(QStringLiteral("光学坐标不是完整周期的居中半像素网格。"));
    }
    const auto rows = obj.value("intensity").toArray();
    if (rows.size() != result.yNm.size()) return fail(QStringLiteral("光强行数与坐标不匹配。"));
    for (const auto& row : rows) {
        if (!row.isArray() || row.toArray().size() != result.xNm.size())
            return fail(QStringLiteral("光强列数与坐标不匹配。"));
        for (const auto& item : row.toArray()) {
            const double number = item.toDouble(-1);
            if (!std::isfinite(number) || number < 0) return fail(QStringLiteral("光强包含无效数值。"));
            result.intensity.push_back(number);
        }
    }
    const auto range = std::minmax_element(result.intensity.cbegin(), result.intensity.cend());
    result.minimum = *range.first;
    result.maximum = *range.second;
    result.contrast = result.maximum + result.minimum > 0
        ? (result.maximum-result.minimum)/(result.maximum+result.minimum) : 0;
    *image = std::move(result);
    return true;
}

double OpticalImage::samplePeriodic(double x, double y) const
{
    const auto index = [this](double coordinate, const QVector<double>& axis, int& first, int& second, double& fraction) {
        double offset = std::fmod((coordinate-axis.first())/periodNm, 1.);
        if (offset < 0) offset += 1.;
        const double t = offset*axis.size();
        first = std::min(static_cast<int>(std::floor(t)), static_cast<int>(axis.size())-1);
        second = (first+1)%axis.size(); fraction = t-first;
    };
    int x0, x1, y0, y1; double fx, fy;
    index(x, xNm, x0, x1, fx); index(y, yNm, y0, y1, fy);
    const auto at = [this](int x, int y) { return intensity[y*xNm.size()+x]; };
    return (1-fy)*((1-fx)*at(x0,y0)+fx*at(x1,y0))
        + fy*((1-fx)*at(x0,y1)+fx*at(x1,y1));
}
