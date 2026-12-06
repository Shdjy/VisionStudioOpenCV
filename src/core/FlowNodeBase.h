#pragma once

#include "IFlowNode.h"
#include <QByteArray>
#include <algorithm>
#include <cmath>
#include <sstream>

/**
 * @brief 原生 DAG 流程图节点通用基类
 *
 * 集中实现参数查找/校验、ROI 集合持久化、结构化结果管理与图像 Base64 序列化，避免各新算子重复样板代码。
 */
class FlowNodeBase : public IFlowNode
{
public:
    ~FlowNodeBase() override = default;

    std::vector<OpParameter>& GetParameters() override
    {
        return _params;
    }

    const std::vector<OpParameter>& GetParameters() const override
    {
        return _params;
    }

    bool SetParameter(const std::string& name, const std::variant<int, double, bool, std::string>& value) override
    {
        OpParameter* param = FindParameter(name);
        if (param == nullptr)
        {
            return false;
        }

        switch (param->Type)
        {
            case ParamType::IntSlider:
            case ParamType::ComboBox:
            {
                if (!std::holds_alternative<int>(value))
                {
                    return false;
                }
                int v = std::get<int>(value);
                if (std::holds_alternative<int>(param->MinValue) && std::holds_alternative<int>(param->MaxValue))
                {
                    int minV = std::get<int>(param->MinValue);
                    int maxV = std::get<int>(param->MaxValue);
                    if (maxV >= minV && (v < minV || v > maxV))
                    {
                        return false;
                    }
                }
                param->Value = v;
                return true;
            }
            case ParamType::DoubleSlider:
            {
                double v = 0.0;
                if (std::holds_alternative<double>(value))
                {
                    v = std::get<double>(value);
                }
                else if (std::holds_alternative<int>(value))
                {
                    v = static_cast<double>(std::get<int>(value));
                }
                else
                {
                    return false;
                }
                if (std::holds_alternative<double>(param->MinValue) && std::holds_alternative<double>(param->MaxValue))
                {
                    double minV = std::get<double>(param->MinValue);
                    double maxV = std::get<double>(param->MaxValue);
                    if (maxV >= minV && (v < minV || v > maxV))
                    {
                        return false;
                    }
                }
                param->Value = v;
                return true;
            }
            case ParamType::CheckBox:
            {
                if (!std::holds_alternative<bool>(value))
                {
                    return false;
                }
                param->Value = std::get<bool>(value);
                return true;
            }
            case ParamType::FilePath:
            {
                if (!std::holds_alternative<std::string>(value))
                {
                    return false;
                }
                param->Value = std::get<std::string>(value);
                return true;
            }
        }
        return false;
    }

    OpParameter* FindParameter(const std::string& name) override
    {
        for (auto& p : _params)
        {
            if (p.Name == name)
            {
                return &p;
            }
        }
        return nullptr;
    }

    const std::vector<RoiRegion>& GetRois() const override
    {
        return _rois;
    }

    void SetRois(const std::vector<RoiRegion>& rois) override
    {
        _rois = rois;
    }

    const std::vector<OpResultItem>& GetLastResults() const override
    {
        return _results;
    }

    void SaveExtraState(QJsonObject& obj) const override
    {
        if (!_rois.empty())
        {
            QJsonArray roiArr;
            for (const auto& roi : _rois)
            {
                roiArr.append(roi.ToJson());
            }
            obj["rois"] = roiArr;
        }
    }

    void LoadExtraState(const QJsonObject& obj) override
    {
        _rois.clear();
        if (obj.contains("rois") && obj["rois"].isArray())
        {
            QJsonArray roiArr = obj["rois"].toArray();
            for (const auto& item : roiArr)
            {
                _rois.push_back(RoiRegion::FromJson(item.toObject()));
            }
        }
    }

protected:
    std::vector<OpParameter> _params;
    std::vector<RoiRegion> _rois;
    std::vector<OpResultItem> _results;

    void ClearResults()
    {
        _results.clear();
    }

    void AddResult(
        const std::string& name,
        const std::string& displayName,
        const std::variant<std::int64_t, double, bool, std::string>& value,
        const std::string& unit = "")
    {
        _results.push_back({ name, displayName, value, unit });
    }

    double GetParamDouble(const std::string& name, double fallback = 0.0) const
    {
        for (const auto& p : _params)
        {
            if (p.Name == name)
            {
                return p.GetDouble();
            }
        }
        return fallback;
    }

    int GetParamInt(const std::string& name, int fallback = 0) const
    {
        for (const auto& p : _params)
        {
            if (p.Name == name)
            {
                return p.GetInt();
            }
        }
        return fallback;
    }

    bool GetParamBool(const std::string& name, bool fallback = false) const
    {
        for (const auto& p : _params)
        {
            if (p.Name == name)
            {
                return p.GetBool();
            }
        }
        return fallback;
    }

    std::string GetParamString(const std::string& name, const std::string& fallback = "") const
    {
        for (const auto& p : _params)
        {
            if (p.Name == name)
            {
                return p.GetString();
            }
        }
        return fallback;
    }

    static std::string ResolveVar(
        const std::map<std::string, std::string>& vars,
        const std::string& key,
        const std::string& fallback)
    {
        auto it = vars.find(key);
        if (it != vars.end() && !it->second.empty())
        {
            return it->second;
        }
        return fallback;
    }

    static QString EncodeMatPngBase64(const cv::Mat& img)
    {
        if (img.empty())
        {
            return "";
        }
        std::vector<uchar> buf;
        if (!cv::imencode(".png", img, buf))
        {
            return "";
        }
        QByteArray bytes(reinterpret_cast<const char*>(buf.data()), static_cast<int>(buf.size()));
        return QString::fromLatin1(bytes.toBase64());
    }

    static cv::Mat DecodeMatPngBase64(const QString& b64)
    {
        if (b64.isEmpty())
        {
            return cv::Mat();
        }
        QByteArray bytes = QByteArray::fromBase64(b64.toLatin1());
        if (bytes.isEmpty())
        {
            return cv::Mat();
        }
        std::vector<uchar> buf(bytes.begin(), bytes.end());
        return cv::imdecode(buf, cv::IMREAD_UNCHANGED);
    }

    static cv::Mat EnsureGrayscale(const cv::Mat& src)
    {
        if (src.empty())
        {
            return cv::Mat();
        }
        if (src.channels() == 1)
        {
            return src;
        }
        cv::Mat gray;
        if (src.channels() == 4)
        {
            cv::cvtColor(src, gray, cv::COLOR_BGRA2GRAY);
        }
        else
        {
            cv::cvtColor(src, gray, cv::COLOR_BGR2GRAY);
        }
        return gray;
    }

    static cv::Mat EnsureBgr(const cv::Mat& src)
    {
        if (src.empty())
        {
            return cv::Mat();
        }
        if (src.channels() == 3)
        {
            return src.clone();
        }
        cv::Mat bgr;
        if (src.channels() == 1)
        {
            cv::cvtColor(src, bgr, cv::COLOR_GRAY2BGR);
        }
        else if (src.channels() == 4)
        {
            cv::cvtColor(src, bgr, cv::COLOR_BGRA2BGR);
        }
        else
        {
            bgr = src.clone();
        }
        return bgr;
    }
};
