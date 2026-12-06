#include "RoiModel.h"
#include <algorithm>
#include <cmath>

namespace
{
constexpr double kPi = 3.14159265358979323846;

double DegToRad(double deg)
{
    return deg * kPi / 180.0;
}

cv::Scalar GetRoleColor(RoiRole role)
{
    switch (role)
    {
        case RoiRole::Locating:
            return cv::Scalar(255, 190, 0);   // 青蓝/天蓝：定位 ROI
        case RoiRole::Inspection:
            return cv::Scalar(0, 220, 90);    // 翠绿：识别 ROI
        case RoiRole::ExcludeMask:
            return cv::Scalar(60, 70, 240);   // 红橙：屏蔽 ROI
        case RoiRole::Measurement:
            return cv::Scalar(0, 215, 255);   // 金黄：测量 ROI
        default:
            return cv::Scalar(200, 200, 200);
    }
}

std::string FormatAsciiRoiTag(const RoiRegion& roi)
{
    std::string roleCode = "ROI";
    switch (roi.Role)
    {
        case RoiRole::Locating:
            roleCode = "LOC";
            break;
        case RoiRole::Inspection:
            roleCode = "INSP";
            break;
        case RoiRole::ExcludeMask:
            roleCode = "MASK";
            break;
        case RoiRole::Measurement:
            roleCode = "MEAS";
            break;
    }

    // OpenCV FONT_HERSHEY_SIMPLEX 仅支持 ASCII，过滤非 ASCII 字符以避免渲染成 '?'
    bool hasNonAscii = false;
    std::string asciiPart;
    for (unsigned char ch : roi.Name)
    {
        if (ch >= 0x20 && ch <= 0x7E)
        {
            asciiPart.push_back(static_cast<char>(ch));
        }
        else if (ch >= 0x80)
        {
            hasNonAscii = true;
        }
    }

    auto trimStr = [](std::string s) {
        while (!s.empty() && (s.front() == ' ' || s.front() == '_'))
        {
            s.erase(s.begin());
        }
        while (!s.empty() && (s.back() == ' ' || s.back() == '_'))
        {
            s.pop_back();
        }
        return s;
    };

    asciiPart = trimStr(asciiPart);
    if (!hasNonAscii && !asciiPart.empty())
    {
        return "[" + roleCode + "] " + asciiPart;
    }

    if (asciiPart.rfind("ROI", 0) == 0)
    {
        asciiPart = trimStr(asciiPart.substr(3));
    }
    if (!asciiPart.empty())
    {
        return "[" + roleCode + " #" + asciiPart + "]";
    }
    if (!roi.Id.empty())
    {
        return "[" + roleCode + "] " + roi.Id;
    }
    return "[" + roleCode + "]";
}
} // namespace

QJsonObject FixturePose::ToJson() const
{
    QJsonObject obj;
    obj["valid"] = Valid;
    obj["centerX"] = Center.x;
    obj["centerY"] = Center.y;
    obj["angleDeg"] = AngleDeg;
    obj["scale"] = Scale;
    obj["score"] = Score;
    obj["hasReference"] = HasReference;
    obj["refCenterX"] = RefCenter.x;
    obj["refCenterY"] = RefCenter.y;
    obj["refAngleDeg"] = RefAngleDeg;
    obj["refScale"] = RefScale;
    return obj;
}

FixturePose FixturePose::FromJson(const QJsonObject& obj)
{
    FixturePose pose;
    pose.Valid = obj["valid"].toBool(false);
    pose.Center.x = obj["centerX"].toDouble(0.0);
    pose.Center.y = obj["centerY"].toDouble(0.0);
    pose.AngleDeg = obj["angleDeg"].toDouble(0.0);
    pose.Scale = obj["scale"].toDouble(1.0);
    pose.Score = obj["score"].toDouble(0.0);
    pose.HasReference = obj["hasReference"].toBool(false);
    pose.RefCenter.x = obj["refCenterX"].toDouble(0.0);
    pose.RefCenter.y = obj["refCenterY"].toDouble(0.0);
    pose.RefAngleDeg = obj["refAngleDeg"].toDouble(0.0);
    pose.RefScale = obj["refScale"].toDouble(1.0);
    return pose;
}

QJsonObject RoiRegion::ToJson() const
{
    QJsonObject obj;
    obj["id"] = QString::fromStdString(Id);
    obj["name"] = QString::fromStdString(Name);
    obj["role"] = static_cast<int>(Role);
    obj["shape"] = static_cast<int>(Shape);
    obj["enabled"] = Enabled;
    obj["centerX"] = Center.x;
    obj["centerY"] = Center.y;
    obj["width"] = Width;
    obj["height"] = Height;
    obj["angleDeg"] = AngleDeg;
    obj["outerRadius"] = OuterRadius;
    obj["innerRadius"] = InnerRadius;
    obj["bindToFixture"] = BindToFixture;
    obj["fixtureNodeId"] = QString::fromStdString(FixtureNodeId);
    obj["recordedInReferenceSpace"] = RecordedInReferenceSpace;

    QJsonArray polyArr;
    for (const auto& pt : PolygonPoints)
    {
        QJsonObject ptObj;
        ptObj["x"] = pt.x;
        ptObj["y"] = pt.y;
        polyArr.append(ptObj);
    }
    obj["polygonPoints"] = polyArr;
    return obj;
}

RoiRegion RoiRegion::FromJson(const QJsonObject& obj)
{
    RoiRegion roi;
    roi.Id = obj["id"].toString().toStdString();
    roi.Name = obj["name"].toString("ROI").toStdString();
    roi.Role = static_cast<RoiRole>(obj["role"].toInt(static_cast<int>(RoiRole::Inspection)));
    roi.Shape = static_cast<RoiShapeType>(obj["shape"].toInt(static_cast<int>(RoiShapeType::Rectangle)));
    roi.Enabled = obj["enabled"].toBool(true);
    roi.Center.x = obj["centerX"].toDouble(100.0);
    roi.Center.y = obj["centerY"].toDouble(100.0);
    roi.Width = obj["width"].toDouble(120.0);
    roi.Height = obj["height"].toDouble(80.0);
    roi.AngleDeg = obj["angleDeg"].toDouble(0.0);
    roi.OuterRadius = obj["outerRadius"].toDouble(60.0);
    roi.InnerRadius = obj["innerRadius"].toDouble(25.0);
    roi.BindToFixture = obj["bindToFixture"].toBool(false);
    roi.FixtureNodeId = obj["fixtureNodeId"].toString().toStdString();
    roi.RecordedInReferenceSpace = obj["recordedInReferenceSpace"].toBool(false);

    QJsonArray polyArr = obj["polygonPoints"].toArray();
    for (const auto& item : polyArr)
    {
        QJsonObject ptObj = item.toObject();
        roi.PolygonPoints.emplace_back(ptObj["x"].toDouble(0.0), ptObj["y"].toDouble(0.0));
    }
    return roi;
}

std::string RoiRoleToDisplayName(RoiRole role)
{
    switch (role)
    {
        case RoiRole::Locating:
            return "定位 ROI";
        case RoiRole::Inspection:
            return "识别 ROI";
        case RoiRole::ExcludeMask:
            return "屏蔽 ROI";
        case RoiRole::Measurement:
            return "测量 ROI";
        default:
            return "未知 ROI";
    }
}

std::string RoiShapeTypeToDisplayName(RoiShapeType shape)
{
    switch (shape)
    {
        case RoiShapeType::Rectangle:
            return "矩形";
        case RoiShapeType::RotatedRect:
            return "旋转矩形";
        case RoiShapeType::Circle:
            return "圆形";
        case RoiShapeType::Ring:
            return "圆环";
        case RoiShapeType::Polygon:
            return "多边形";
        default:
            return "未知形状";
    }
}

cv::Matx23d FixtureTransformUtils::ComputeAffine(const FixturePose& pose)
{
    if (!pose.Valid || !pose.HasReference)
    {
        return cv::Matx23d(1.0, 0.0, 0.0,
                           0.0, 1.0, 0.0);
    }

    double refScale = (std::abs(pose.RefScale) > 1e-6) ? pose.RefScale : 1.0;
    double scale = pose.Scale / refScale;
    double deltaRad = DegToRad(pose.AngleDeg - pose.RefAngleDeg);
    double cosA = std::cos(deltaRad) * scale;
    double sinA = std::sin(deltaRad) * scale;

    // P_cur = R * (P_ref - RefCenter) + Center
    double tx = pose.Center.x - (cosA * pose.RefCenter.x - sinA * pose.RefCenter.y);
    double ty = pose.Center.y - (sinA * pose.RefCenter.x + cosA * pose.RefCenter.y);

    return cv::Matx23d(cosA, -sinA, tx,
                       sinA,  cosA, ty);
}

cv::Matx23d FixtureTransformUtils::ComputeInverseAffine(const FixturePose& pose)
{
    if (!pose.Valid || !pose.HasReference)
    {
        return cv::Matx23d(1.0, 0.0, 0.0,
                           0.0, 1.0, 0.0);
    }

    double refScale = (std::abs(pose.RefScale) > 1e-6) ? pose.RefScale : 1.0;
    double scale = pose.Scale / refScale;
    if (std::abs(scale) < 1e-6)
    {
        scale = 1.0;
    }

    double invDeltaRad = -DegToRad(pose.AngleDeg - pose.RefAngleDeg);
    double invScale = 1.0 / scale;
    double cosInv = std::cos(invDeltaRad) * invScale;
    double sinInv = std::sin(invDeltaRad) * invScale;

    // P_ref = R^-1 * (P_cur - Center) + RefCenter
    double tx = pose.RefCenter.x - (cosInv * pose.Center.x - sinInv * pose.Center.y);
    double ty = pose.RefCenter.y - (sinInv * pose.Center.x + cosInv * pose.Center.y);

    return cv::Matx23d(cosInv, -sinInv, tx,
                       sinInv,  cosInv, ty);
}

cv::Point2d FixtureTransformUtils::ApplyAffinePoint(const cv::Point2d& pt, const cv::Matx23d& m)
{
    return cv::Point2d(
        m(0, 0) * pt.x + m(0, 1) * pt.y + m(0, 2),
        m(1, 0) * pt.x + m(1, 1) * pt.y + m(1, 2));
}

RoiRegion FixtureTransformUtils::TransformRoi(const RoiRegion& refRoi, const FixturePose& pose)
{
    if (!refRoi.BindToFixture || !pose.Valid || !pose.HasReference)
    {
        return refRoi;
    }

    RoiRegion out = refRoi;
    cv::Matx23d m = ComputeAffine(pose);
    double refScale = (std::abs(pose.RefScale) > 1e-6) ? pose.RefScale : 1.0;
    double scale = pose.Scale / refScale;
    double deltaAngle = pose.AngleDeg - pose.RefAngleDeg;

    out.Center = ApplyAffinePoint(refRoi.Center, m);
    out.Width = refRoi.Width * scale;
    out.Height = refRoi.Height * scale;
    out.OuterRadius = refRoi.OuterRadius * scale;
    out.InnerRadius = refRoi.InnerRadius * scale;
    out.AngleDeg = refRoi.AngleDeg + deltaAngle;

    if (out.Shape == RoiShapeType::Rectangle && std::abs(deltaAngle) > 1e-3)
    {
        // 当存在旋转修正时，轴对齐矩形升级为旋转矩形以保持精确跟随
        out.Shape = RoiShapeType::RotatedRect;
    }

    out.PolygonPoints.clear();
    out.PolygonPoints.reserve(refRoi.PolygonPoints.size());
    for (const auto& pt : refRoi.PolygonPoints)
    {
        out.PolygonPoints.push_back(ApplyAffinePoint(pt, m));
    }

    return out;
}

RoiRegion FixtureTransformUtils::InverseTransformRoi(
    const RoiRegion& dispRoi,
    const FixturePose& pose,
    RoiShapeType originalShape)
{
    if (!dispRoi.BindToFixture || !pose.Valid || !pose.HasReference)
    {
        return dispRoi;
    }

    RoiRegion out = dispRoi;
    cv::Matx23d invM = ComputeInverseAffine(pose);
    double refScale = (std::abs(pose.RefScale) > 1e-6) ? pose.RefScale : 1.0;
    double scale = pose.Scale / refScale;
    if (std::abs(scale) < 1e-6)
    {
        scale = 1.0;
    }
    double deltaAngle = pose.AngleDeg - pose.RefAngleDeg;

    out.Shape = originalShape;
    out.Center = ApplyAffinePoint(dispRoi.Center, invM);
    out.Width = dispRoi.Width / scale;
    out.Height = dispRoi.Height / scale;
    out.OuterRadius = dispRoi.OuterRadius / scale;
    out.InnerRadius = dispRoi.InnerRadius / scale;
    out.AngleDeg = (originalShape == RoiShapeType::Rectangle) ? 0.0 : (dispRoi.AngleDeg - deltaAngle);

    out.PolygonPoints.clear();
    out.PolygonPoints.reserve(dispRoi.PolygonPoints.size());
    for (const auto& pt : dispRoi.PolygonPoints)
    {
        out.PolygonPoints.push_back(ApplyAffinePoint(pt, invM));
    }

    return out;
}

cv::Rect FixtureTransformUtils::ComputeBoundingRect(const RoiRegion& roi, const cv::Size& imageBounds)
{
    if (imageBounds.width <= 0 || imageBounds.height <= 0)
    {
        return cv::Rect();
    }

    cv::Rect rawRect;
    switch (roi.Shape)
    {
        case RoiShapeType::Rectangle:
        {
            int x = static_cast<int>(std::floor(roi.Center.x - roi.Width * 0.5));
            int y = static_cast<int>(std::floor(roi.Center.y - roi.Height * 0.5));
            int w = static_cast<int>(std::ceil(roi.Width));
            int h = static_cast<int>(std::ceil(roi.Height));
            rawRect = cv::Rect(x, y, std::max(1, w), std::max(1, h));
            break;
        }
        case RoiShapeType::RotatedRect:
        {
            cv::RotatedRect rr(
                cv::Point2f(static_cast<float>(roi.Center.x), static_cast<float>(roi.Center.y)),
                cv::Size2f(static_cast<float>(std::max(1.0, roi.Width)), static_cast<float>(std::max(1.0, roi.Height))),
                static_cast<float>(roi.AngleDeg));
            rawRect = rr.boundingRect();
            break;
        }
        case RoiShapeType::Circle:
        case RoiShapeType::Ring:
        {
            int r = static_cast<int>(std::ceil(std::max(1.0, roi.OuterRadius)));
            rawRect = cv::Rect(
                static_cast<int>(std::floor(roi.Center.x - r)),
                static_cast<int>(std::floor(roi.Center.y - r)),
                r * 2,
                r * 2);
            break;
        }
        case RoiShapeType::Polygon:
        {
            if (roi.PolygonPoints.empty())
            {
                return cv::Rect();
            }
            std::vector<cv::Point> pts;
            pts.reserve(roi.PolygonPoints.size());
            for (const auto& p : roi.PolygonPoints)
            {
                pts.emplace_back(static_cast<int>(std::round(p.x)), static_cast<int>(std::round(p.y)));
            }
            rawRect = cv::boundingRect(pts);
            break;
        }
    }

    cv::Rect fullRect(0, 0, imageBounds.width, imageBounds.height);
    return rawRect & fullRect;
}

cv::Mat FixtureTransformUtils::RasterizeRoiMask(const RoiRegion& roi, const cv::Size& maskSize)
{
    if (maskSize.width <= 0 || maskSize.height <= 0 || !roi.Enabled)
    {
        return cv::Mat();
    }

    cv::Mat mask = cv::Mat::zeros(maskSize, CV_8UC1);
    switch (roi.Shape)
    {
        case RoiShapeType::Rectangle:
        {
            cv::Rect r = ComputeBoundingRect(roi, maskSize);
            if (!r.empty())
            {
                cv::rectangle(mask, r, cv::Scalar(255), cv::FILLED);
            }
            break;
        }
        case RoiShapeType::RotatedRect:
        {
            cv::RotatedRect rr(
                cv::Point2f(static_cast<float>(roi.Center.x), static_cast<float>(roi.Center.y)),
                cv::Size2f(static_cast<float>(std::max(1.0, roi.Width)), static_cast<float>(std::max(1.0, roi.Height))),
                static_cast<float>(roi.AngleDeg));
            cv::Point2f vertices[4];
            rr.points(vertices);
            std::vector<cv::Point> poly;
            poly.reserve(4);
            for (int i = 0; i < 4; ++i)
            {
                poly.emplace_back(static_cast<int>(std::round(vertices[i].x)),
                                  static_cast<int>(std::round(vertices[i].y)));
            }
            cv::fillConvexPoly(mask, poly, cv::Scalar(255));
            break;
        }
        case RoiShapeType::Circle:
        {
            cv::Point center(static_cast<int>(std::round(roi.Center.x)),
                             static_cast<int>(std::round(roi.Center.y)));
            int r = static_cast<int>(std::round(std::max(1.0, roi.OuterRadius)));
            cv::circle(mask, center, r, cv::Scalar(255), cv::FILLED);
            break;
        }
        case RoiShapeType::Ring:
        {
            cv::Point center(static_cast<int>(std::round(roi.Center.x)),
                             static_cast<int>(std::round(roi.Center.y)));
            int rOut = static_cast<int>(std::round(std::max(2.0, roi.OuterRadius)));
            int rIn = static_cast<int>(std::round(std::max(0.0, std::min(roi.InnerRadius, roi.OuterRadius - 1.0))));
            cv::circle(mask, center, rOut, cv::Scalar(255), cv::FILLED);
            if (rIn > 0)
            {
                cv::circle(mask, center, rIn, cv::Scalar(0), cv::FILLED);
            }
            break;
        }
        case RoiShapeType::Polygon:
        {
            if (roi.PolygonPoints.size() >= 3)
            {
                std::vector<cv::Point> poly;
                poly.reserve(roi.PolygonPoints.size());
                for (const auto& p : roi.PolygonPoints)
                {
                    poly.emplace_back(static_cast<int>(std::round(p.x)),
                                      static_cast<int>(std::round(p.y)));
                }
                std::vector<std::vector<cv::Point>> polys{poly};
                cv::fillPoly(mask, polys, cv::Scalar(255));
            }
            break;
        }
    }
    return mask;
}

cv::Mat FixtureTransformUtils::RasterizeCompositeMask(
    const std::vector<RoiRegion>& rois,
    const cv::Size& maskSize,
    const FixturePose* pose,
    const RoiRole* targetRole)
{
    if (maskSize.width <= 0 || maskSize.height <= 0)
    {
        return cv::Mat();
    }

    cv::Mat includeMask = cv::Mat::zeros(maskSize, CV_8UC1);
    cv::Mat excludeMask = cv::Mat::zeros(maskSize, CV_8UC1);
    bool hasPositiveRoi = false;

    for (const auto& rawRoi : rois)
    {
        if (!rawRoi.Enabled)
        {
            continue;
        }

        RoiRegion activeRoi = (pose && pose->Valid) ? TransformRoi(rawRoi, *pose) : rawRoi;
        if (activeRoi.Role == RoiRole::ExcludeMask)
        {
            cv::Mat m = RasterizeRoiMask(activeRoi, maskSize);
            if (!m.empty())
            {
                cv::bitwise_or(excludeMask, m, excludeMask);
            }
            continue;
        }

        if (targetRole != nullptr && activeRoi.Role != *targetRole)
        {
            continue;
        }

        cv::Mat m = RasterizeRoiMask(activeRoi, maskSize);
        if (!m.empty())
        {
            cv::bitwise_or(includeMask, m, includeMask);
            hasPositiveRoi = true;
        }
    }

    if (!hasPositiveRoi)
    {
        includeMask.setTo(255);
    }

    cv::Mat finalMask;
    cv::Mat invExclude;
    cv::bitwise_not(excludeMask, invExclude);
    cv::bitwise_and(includeMask, invExclude, finalMask);
    return finalMask;
}

bool FixtureTransformUtils::ExtractAlignedRoiPatch(
    const cv::Mat& sourceImage,
    const RoiRegion& roi,
    const FixturePose* pose,
    const std::vector<RoiRegion>& excludeMasks,
    cv::Mat& outPatch,
    cv::Matx23d* outPatchToSource)
{
    if (sourceImage.empty() || !roi.Enabled)
    {
        return false;
    }

    RoiRegion activeRoi = (pose && pose->Valid) ? TransformRoi(roi, *pose) : roi;

    // 合成屏蔽掩膜
    cv::Mat working = sourceImage.clone();
    if (!excludeMasks.empty())
    {
        cv::Mat excludeAccum = cv::Mat::zeros(sourceImage.size(), CV_8UC1);
        for (const auto& ex : excludeMasks)
        {
            if (!ex.Enabled || ex.Role != RoiRole::ExcludeMask)
            {
                continue;
            }
            RoiRegion activeEx = (pose && pose->Valid) ? TransformRoi(ex, *pose) : ex;
            cv::Mat exMask = RasterizeRoiMask(activeEx, sourceImage.size());
            if (!exMask.empty())
            {
                cv::bitwise_or(excludeAccum, exMask, excludeAccum);
            }
        }
        working.setTo(cv::Scalar::all(0), excludeAccum);
    }

    // 旋转矩形支持仿射拉正裁剪
    if (activeRoi.Shape == RoiShapeType::RotatedRect && std::abs(activeRoi.AngleDeg) > 1e-3)
    {
        int w = std::max(2, static_cast<int>(std::round(activeRoi.Width)));
        int h = std::max(2, static_cast<int>(std::round(activeRoi.Height)));
        cv::Mat rotMat = cv::getRotationMatrix2D(
            cv::Point2f(static_cast<float>(activeRoi.Center.x), static_cast<float>(activeRoi.Center.y)),
            activeRoi.AngleDeg,
            1.0);
        rotMat.at<double>(0, 2) += (w * 0.5) - activeRoi.Center.x;
        rotMat.at<double>(1, 2) += (h * 0.5) - activeRoi.Center.y;

        cv::warpAffine(working, outPatch, rotMat, cv::Size(w, h), cv::INTER_LINEAR, cv::BORDER_CONSTANT, cv::Scalar::all(0));

        if (outPatchToSource != nullptr)
        {
            cv::Mat invRot;
            cv::invertAffineTransform(rotMat, invRot);
            *outPatchToSource = cv::Matx23d(
                invRot.at<double>(0, 0), invRot.at<double>(0, 1), invRot.at<double>(0, 2),
                invRot.at<double>(1, 0), invRot.at<double>(1, 1), invRot.at<double>(1, 2));
        }
        return !outPatch.empty();
    }

    cv::Rect bound = ComputeBoundingRect(activeRoi, sourceImage.size());
    if (bound.empty())
    {
        return false;
    }

    cv::Mat patchMask = RasterizeRoiMask(activeRoi, sourceImage.size());
    cv::Mat cropped = working(bound).clone();
    if (!patchMask.empty())
    {
        cv::Mat maskCrop = patchMask(bound);
        cv::Mat invMask;
        cv::bitwise_not(maskCrop, invMask);
        cropped.setTo(cv::Scalar::all(0), invMask);
    }

    outPatch = std::move(cropped);
    if (outPatchToSource != nullptr)
    {
        *outPatchToSource = cv::Matx23d(
            1.0, 0.0, static_cast<double>(bound.x),
            0.0, 1.0, static_cast<double>(bound.y));
    }
    return !outPatch.empty();
}

void FixtureTransformUtils::DrawRoiOverlay(cv::Mat& canvas, const RoiRegion& roi, const FixturePose* pose)
{
    if (canvas.empty() || !roi.Enabled)
    {
        return;
    }
    if (canvas.channels() == 1)
    {
        cv::cvtColor(canvas, canvas, cv::COLOR_GRAY2BGR);
    }

    RoiRegion activeRoi = (pose && pose->Valid) ? TransformRoi(roi, *pose) : roi;
    cv::Scalar color = GetRoleColor(activeRoi.Role);
    cv::Point labelPos(static_cast<int>(activeRoi.Center.x), static_cast<int>(activeRoi.Center.y));

    switch (activeRoi.Shape)
    {
        case RoiShapeType::Rectangle:
        {
            cv::Rect r = ComputeBoundingRect(activeRoi, canvas.size());
            cv::rectangle(canvas, r, color, 2, cv::LINE_AA);
            labelPos = cv::Point(r.x, std::max(14, r.y - 4));
            break;
        }
        case RoiShapeType::RotatedRect:
        {
            cv::RotatedRect rr(
                cv::Point2f(static_cast<float>(activeRoi.Center.x), static_cast<float>(activeRoi.Center.y)),
                cv::Size2f(static_cast<float>(std::max(1.0, activeRoi.Width)), static_cast<float>(std::max(1.0, activeRoi.Height))),
                static_cast<float>(activeRoi.AngleDeg));
            cv::Point2f pts[4];
            rr.points(pts);
            for (int i = 0; i < 4; ++i)
            {
                cv::line(canvas, pts[i], pts[(i + 1) % 4], color, 2, cv::LINE_AA);
            }
            labelPos = cv::Point(static_cast<int>(pts[1].x), std::max(14, static_cast<int>(pts[1].y) - 4));
            break;
        }
        case RoiShapeType::Circle:
        {
            cv::Point c(static_cast<int>(std::round(activeRoi.Center.x)),
                        static_cast<int>(std::round(activeRoi.Center.y)));
            int r = static_cast<int>(std::round(std::max(1.0, activeRoi.OuterRadius)));
            cv::circle(canvas, c, r, color, 2, cv::LINE_AA);
            labelPos = cv::Point(std::max(4, c.x - r), std::max(14, c.y - r - 4));
            break;
        }
        case RoiShapeType::Ring:
        {
            cv::Point c(static_cast<int>(std::round(activeRoi.Center.x)),
                        static_cast<int>(std::round(activeRoi.Center.y)));
            int rOut = static_cast<int>(std::round(std::max(2.0, activeRoi.OuterRadius)));
            int rIn = static_cast<int>(std::round(std::max(0.0, activeRoi.InnerRadius)));
            cv::circle(canvas, c, rOut, color, 2, cv::LINE_AA);
            if (rIn > 0)
            {
                cv::circle(canvas, c, rIn, color, 1, cv::LINE_AA);
            }
            labelPos = cv::Point(std::max(4, c.x - rOut), std::max(14, c.y - rOut - 4));
            break;
        }
        case RoiShapeType::Polygon:
        {
            if (activeRoi.PolygonPoints.size() >= 2)
            {
                std::vector<cv::Point> pts;
                pts.reserve(activeRoi.PolygonPoints.size());
                for (const auto& p : activeRoi.PolygonPoints)
                {
                    pts.emplace_back(static_cast<int>(std::round(p.x)), static_cast<int>(std::round(p.y)));
                }
                cv::polylines(canvas, pts, true, color, 2, cv::LINE_AA);
                labelPos = cv::Point(pts[0].x, std::max(14, pts[0].y - 4));
            }
            break;
        }
    }

    const std::string tagText = FormatAsciiRoiTag(activeRoi);
    if (!tagText.empty())
    {
        int baseLine = 0;
        cv::Size tSz = cv::getTextSize(tagText, cv::FONT_HERSHEY_SIMPLEX, 0.42, 1, &baseLine);
        cv::Rect bound = ComputeBoundingRect(activeRoi, canvas.size());
        // 尽量放置于 ROI 左下角内侧，避免与外部顶部 Qt 中文标题标签重影
        cv::Point drawOrg = labelPos;
        if (bound.width >= tSz.width + 12 && bound.height >= tSz.height + 14)
        {
            drawOrg = cv::Point(bound.x + 5, bound.y + bound.height - 6);
        }
        cv::Rect bgRect(
            std::clamp(drawOrg.x - 2, 0, std::max(0, canvas.cols - 2)),
            std::clamp(drawOrg.y - tSz.height - 3, 0, std::max(0, canvas.rows - 2)),
            std::min(tSz.width + 6, std::max(1, canvas.cols - drawOrg.x + 2)),
            std::min(tSz.height + baseLine + 4, std::max(1, canvas.rows - drawOrg.y + tSz.height + 3)));
        if (bgRect.width > 2 && bgRect.height > 2)
        {
            cv::Mat sub = canvas(bgRect);
            sub = sub * 0.45;
        }
        cv::putText(canvas, tagText, drawOrg, cv::FONT_HERSHEY_SIMPLEX, 0.42, color, 1, cv::LINE_AA);
    }
}
