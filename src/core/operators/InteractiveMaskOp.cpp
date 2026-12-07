#include "InteractiveMaskOp.h"
#include "../PipelineContext.h"
#include <sstream>

InteractiveMaskOp::InteractiveMaskOp()
{
    // 0. 掩码生成模式
    OpParameter shapeParam;
    shapeParam.Name = "shape";
    shapeParam.DisplayName = "掩码生成模式 (Mask Shape/Mode)";
    shapeParam.Type = ParamType::ComboBox;
    shapeParam.Value = 0; // 矩形
    shapeParam.EnumOptions = {
        "矩形形状掩码 (Rectangle ROI)",
        "圆形/椭圆形状掩码 (Circle/Ellipse ROI)",
        "圆环/椭圆环掩码 (Ring/Annulus ROI)",
        "正多边形掩码 (Regular Polygon ROI)",
        "旋转矩形掩码 (Rotated Rectangle ROI)",
        "原图亮度阈值自动掩码 (Threshold Auto Mask)"
    };
    _params.push_back(shapeParam);

    // 1. 作用目标
    OpParameter targetParam;
    targetParam.Name = "targetSource";
    targetParam.DisplayName = "作用目标图像 (Target Image)";
    targetParam.Type = ParamType::ComboBox;
    targetParam.Value = 0;
    targetParam.EnumOptions = {
        "当前流水线输入图像 (Current Input)",
        "原始基准输入图像 (Original Source Image)"
    };
    _params.push_back(targetParam);

    // 2. 复合操作动作
    OpParameter actionParam;
    actionParam.Name = "action";
    actionParam.DisplayName = "掩码复合操作 (Mask Action)";
    actionParam.Type = ParamType::ComboBox;
    actionParam.Value = 0; // 仅保留ROI
    actionParam.EnumOptions = {
        "仅提取ROI区域 (纯黑背景)",
        "仅提取ROI区域 (纯白背景)",
        "反转剔除ROI区域 (挖空目标)",
        "掩码内局部高斯滤波 (Local Blur)",
        "掩码内局部USM锐化 (Local Sharpen)",
        "掩码内局部对比度增强 (Local Contrast)",
        "半透明红色高亮标注 (Highlight Mask Overlay)",
        "仅输出单通道二值掩码 (Output Mask Only)"
    };
    _params.push_back(actionParam);

    // 3. ROI X
    OpParameter xParam;
    xParam.Name = "roiX";
    xParam.DisplayName = "ROI 中心/左上角 X (px)";
    xParam.Type = ParamType::IntSlider;
    xParam.Value = 50;
    xParam.MinValue = 0;
    xParam.MaxValue = 4000;
    xParam.Step = 5;
    _params.push_back(xParam);

    // 4. ROI Y
    OpParameter yParam;
    yParam.Name = "roiY";
    yParam.DisplayName = "ROI 中心/左上角 Y (px)";
    yParam.Type = ParamType::IntSlider;
    yParam.Value = 50;
    yParam.MinValue = 0;
    yParam.MaxValue = 4000;
    yParam.Step = 5;
    _params.push_back(yParam);

    // 5. ROI Width
    OpParameter wParam;
    wParam.Name = "roiW";
    wParam.DisplayName = "ROI 宽度/外径 Width (px)";
    wParam.Type = ParamType::IntSlider;
    wParam.Value = 200;
    wParam.MinValue = 10;
    wParam.MaxValue = 4000;
    wParam.Step = 5;
    _params.push_back(wParam);

    // 6. ROI Height
    OpParameter hParam;
    hParam.Name = "roiH";
    hParam.DisplayName = "ROI 高度/外径 Height (px)";
    hParam.Type = ParamType::IntSlider;
    hParam.Value = 150;
    hParam.MinValue = 10;
    hParam.MaxValue = 4000;
    hParam.Step = 5;
    _params.push_back(hParam);

    // 7. 阈值数值
    OpParameter threshParam;
    threshParam.Name = "threshVal";
    threshParam.DisplayName = "自动掩码分割阈值 (Threshold Cutoff)";
    threshParam.Type = ParamType::IntSlider;
    threshParam.Value = 128;
    threshParam.MinValue = 1;
    threshParam.MaxValue = 254;
    threshParam.Step = 1;
    _params.push_back(threshParam);

    // 8. 边缘羽化
    OpParameter featherParam;
    featherParam.Name = "featherSize";
    featherParam.DisplayName = "边缘羽化平滑 (Feathering px)";
    featherParam.Type = ParamType::IntSlider;
    featherParam.Value = 0;
    featherParam.MinValue = 0;
    featherParam.MaxValue = 50;
    featherParam.Step = 2;
    _params.push_back(featherParam);

    // 9. 正多边形边数
    OpParameter polyParam;
    polyParam.Name = "polySides";
    polyParam.DisplayName = "正多边形边数 (Polygon Sides: 3~12)";
    polyParam.Type = ParamType::IntSlider;
    polyParam.Value = 6;
    polyParam.MinValue = 3;
    polyParam.MaxValue = 12;
    polyParam.Step = 1;
    _params.push_back(polyParam);

    // 10. 圆环内径比例 (%)
    OpParameter innerParam;
    innerParam.Name = "innerRatio";
    innerParam.DisplayName = "圆环内径占比 (Ring Inner Ratio %)";
    innerParam.Type = ParamType::IntSlider;
    innerParam.Value = 50;
    innerParam.MinValue = 10;
    innerParam.MaxValue = 90;
    innerParam.Step = 5;
    _params.push_back(innerParam);

    // 11. 旋转角度 (deg)
    OpParameter angleParam;
    angleParam.Name = "roiAngle";
    angleParam.DisplayName = "选区旋转角度 (Angle °)";
    angleParam.Type = ParamType::IntSlider;
    angleParam.Value = 0;
    angleParam.MinValue = 0;
    angleParam.MaxValue = 360;
    angleParam.Step = 5;
    _params.push_back(angleParam);
}

std::string InteractiveMaskOp::GetPrincipleDoc() const
{
    return "### 📘 算子原理：交互式多几何复合掩码与局部作用 (Interactive Mask ROI)\n\n"
           "**【核心思想】**\n"
           "掩码（Mask）是工业视觉中控制计算作用域与隔离无关背景干扰的核心工具。本算子支持矩形、椭圆、圆环、正多边形及旋转矩形几何生成与局部图像滤波增强。\n\n"
           "**【数学掩码布尔与加权模型】**\n"
           "```\n"
           "   - 区域提取 (掩码截取): dst(x, y) = I(x, y) · [ M(x, y) / 255 ]\n"
           "   - 局部滤波合成:       dst(x, y) = I_proc(x, y) · M_norm + I_orig(x, y) · (1 - M_norm)\n"
           "```\n\n"
           "**【工程应用建议】**\n"
           "- 屏蔽复杂工装夹具背景，限制后续算子仅在关键测量区域（ROI）内执行运算。";
}

void InteractiveMaskOp::SetRoiGeometry(int x, int y, int w, int h)
{
    SetParameter("roiX", x);
    SetParameter("roiY", y);
    SetParameter("roiW", w);
    SetParameter("roiH", h);
}

void InteractiveMaskOp::SetShape(MaskShape shape)
{
    SetParameter("shape", static_cast<int>(shape));
}

void InteractiveMaskOp::SetAction(MaskAction action)
{
    SetParameter("action", static_cast<int>(action));
}

bool InteractiveMaskOp::Process(const cv::Mat& input, cv::Mat& output, std::string& errorMsg)
{
    if (input.empty()) { errorMsg = "输入图像为空"; return false; }

    int shape = _params[0].GetInt();
    int targetSrc = _params[1].GetInt();
    int action = _params[2].GetInt();
    int rx = _params[3].GetInt();
    int ry = _params[4].GetInt();
    int rw = _params[5].GetInt();
    int rh = _params[6].GetInt();
    int threshVal = _params[7].GetInt();
    int feather = _params[8].GetInt();
    int polySides = (_params.size() > 9) ? _params[9].GetInt() : 6;
    int innerRatio = (_params.size() > 10) ? _params[10].GetInt() : 50;
    int angle = (_params.size() > 11) ? _params[11].GetInt() : 0;

    // 确定底图
    cv::Mat targetImg = input;
    if (targetSrc == 1)
    {
        cv::Mat orig = PipelineContext::Instance().GetSourceImage();
        if (!orig.empty()) targetImg = orig;
    }
    if (targetImg.size() != input.size())
    {
        cv::resize(targetImg, targetImg, input.size());
    }

    try
    {
        // 1. 生成单通道 0/255 掩码
        cv::Mat mask = cv::Mat::zeros(input.size(), CV_8UC1);

        if (shape == 0) // 0: 矩形选区
        {
            cv::Rect roi(rx, ry, rw, rh);
            roi = roi & cv::Rect(0, 0, input.cols, input.rows);
            if (roi.width > 0 && roi.height > 0)
            {
                mask(roi).setTo(255);
            }
        }
        else if (shape == 1) // 1: 圆形/椭圆选区
        {
            cv::Point center(rx + rw / 2, ry + rh / 2);
            cv::Size axes(std::max(1, rw / 2), std::max(1, rh / 2));
            cv::ellipse(mask, center, axes, static_cast<double>(angle), 0, 360, cv::Scalar(255), -1);
        }
        else if (shape == 2) // 2: 圆环/椭圆环选区 (Ring / Annulus)
        {
            cv::Point center(rx + rw / 2, ry + rh / 2);
            cv::Size outerAxes(std::max(2, rw / 2), std::max(2, rh / 2));
            int innerW = std::max(1, (rw / 2) * innerRatio / 100);
            int innerH = std::max(1, (rh / 2) * innerRatio / 100);
            cv::Size innerAxes(innerW, innerH);

            cv::ellipse(mask, center, outerAxes, static_cast<double>(angle), 0, 360, cv::Scalar(255), -1);
            cv::ellipse(mask, center, innerAxes, static_cast<double>(angle), 0, 360, cv::Scalar(0), -1);
        }
        else if (shape == 3) // 3: 正多边形选区 (Regular Polygon)
        {
            int n = std::max(3, polySides);
            cv::Point2f center(rx + rw / 2.0f, ry + rh / 2.0f);
            float radiusX = std::max(1.0f, rw / 2.0f);
            float radiusY = std::max(1.0f, rh / 2.0f);
            double baseRad = angle * CV_PI / 180.0 - CV_PI / 2.0;

            std::vector<cv::Point> polyPts(n);
            for (int k = 0; k < n; ++k)
            {
                double theta = baseRad + (2.0 * CV_PI * k) / n;
                int px = static_cast<int>(std::round(center.x + radiusX * std::cos(theta)));
                int py = static_cast<int>(std::round(center.y + radiusY * std::sin(theta)));
                polyPts[k] = cv::Point(px, py);
            }
            std::vector<std::vector<cv::Point>> ptsList = { polyPts };
            cv::fillPoly(mask, ptsList, cv::Scalar(255));
        }
        else if (shape == 4) // 4: 旋转矩形选区 (Rotated Rectangle)
        {
            cv::Point2f center(rx + rw / 2.0f, ry + rh / 2.0f);
            cv::RotatedRect rRect(center, cv::Size2f(static_cast<float>(rw), static_cast<float>(rh)), static_cast<float>(angle));
            cv::Point2f pts4[4];
            rRect.points(pts4);
            std::vector<cv::Point> ptsList(4);
            for (int k = 0; k < 4; ++k)
            {
                ptsList[k] = cv::Point(static_cast<int>(std::round(pts4[k].x)), static_cast<int>(std::round(pts4[k].y)));
            }
            std::vector<std::vector<cv::Point>> polys = { ptsList };
            cv::fillPoly(mask, polys, cv::Scalar(255));
        }
        else // 5: 阈值自动掩码
        {
            cv::Mat gray = input;
            if (input.channels() > 1) cv::cvtColor(input, gray, cv::COLOR_BGR2GRAY);
            cv::threshold(gray, mask, threshVal, 255, cv::THRESH_BINARY);
        }

        // 羽化处理
        if (feather > 0)
        {
            int ksize = (feather % 2 == 0) ? (feather + 1) : feather;
            cv::GaussianBlur(mask, mask, cv::Size(ksize, ksize), 0);
        }

        // 2. 根据 Action 执行复合操作
        if (action == 7) // 仅输出掩码
        {
            cv::cvtColor(mask, output, cv::COLOR_GRAY2BGR);
            return true;
        }

        if (action == 0) // 仅保留ROI (纯黑背景)
        {
            output = cv::Mat::zeros(targetImg.size(), targetImg.type());
            targetImg.copyTo(output, mask);
        }
        else if (action == 1) // 仅保留ROI (纯白背景)
        {
            output = cv::Mat(targetImg.size(), targetImg.type(), cv::Scalar::all(255));
            targetImg.copyTo(output, mask);
        }
        else if (action == 2) // 反转剔除ROI
        {
            cv::Mat invMask;
            cv::bitwise_not(mask, invMask);
            output = cv::Mat::zeros(targetImg.size(), targetImg.type());
            targetImg.copyTo(output, invMask);
        }
        else if (action == 3) // 局部高斯模糊
        {
            cv::Mat localBlurred;
            cv::GaussianBlur(targetImg, localBlurred, cv::Size(21, 21), 5.0);
            output = targetImg.clone();
            localBlurred.copyTo(output, mask);
        }
        else if (action == 4) // 局部USM锐化
        {
            cv::Mat blurred, localSharpened;
            cv::GaussianBlur(targetImg, blurred, cv::Size(0, 0), 3.0);
            cv::addWeighted(targetImg, 2.0, blurred, -1.0, 0, localSharpened);
            output = targetImg.clone();
            localSharpened.copyTo(output, mask);
        }
        else if (action == 5) // 局部对比度增强
        {
            cv::Mat localEnhanced;
            targetImg.convertTo(localEnhanced, -1, 1.5, 20);
            output = targetImg.clone();
            localEnhanced.copyTo(output, mask);
        }
        else if (action == 6) // 半透明红色高亮标注覆盖
        {
            cv::Mat redOverlay = targetImg.clone();
            cv::Mat redColor(targetImg.size(), targetImg.type(), cv::Scalar(0, 0, 255));
            cv::addWeighted(targetImg, 0.6, redColor, 0.4, 0, redOverlay);
            output = targetImg.clone();
            redOverlay.copyTo(output, mask);
            // 绘制黄色边框辅助线
            cv::Rect roi(rx, ry, rw, rh);
            roi = roi & cv::Rect(0, 0, input.cols, input.rows);
            if (roi.width > 0 && roi.height > 0)
            {
                cv::rectangle(output, roi, cv::Scalar(0, 255, 255), 2);
            }
        }
        return true;
    }
    catch (const cv::Exception& e)
    {
        errorMsg = e.what();
        return false;
    }
}

std::string InteractiveMaskOp::GenerateCppCode(const std::string& inVar, const std::string& outVar) const
{
    int shape = _params[0].GetInt();
    int action = _params[2].GetInt();
    int rx = _params[3].GetInt();
    int ry = _params[4].GetInt();
    int rw = _params[5].GetInt();
    int rh = _params[6].GetInt();
    int threshVal = _params[7].GetInt();
    int polySides = (_params.size() > 9) ? _params[9].GetInt() : 6;
    int innerRatio = (_params.size() > 10) ? _params[10].GetInt() : 50;
    int angle = (_params.size() > 11) ? _params[11].GetInt() : 0;

    std::stringstream ss;
    ss << "// 交互式掩码创建与局部作用运算\n"
       << "cv::Mat mask = cv::Mat::zeros(" << inVar << ".size(), CV_8UC1);\n";
    if (shape == 0)
    {
        ss << "cv::Rect roi = cv::Rect(" << rx << ", " << ry << ", " << rw << ", " << rh << ") & cv::Rect(0, 0, mask.cols, mask.rows);\n"
           << "if (roi.width > 0 && roi.height > 0) { mask(roi).setTo(255); }\n";
    }
    else if (shape == 1)
    {
        ss << "cv::ellipse(mask, cv::Point(" << (rx + rw / 2) << ", " << (ry + rh / 2) << "), cv::Size(std::max(1, " << (rw / 2) << "), std::max(1, " << (rh / 2) << ")), " << angle << ", 0, 360, cv::Scalar(255), -1);\n";
    }
    else if (shape == 2)
    {
        ss << "cv::ellipse(mask, cv::Point(" << (rx + rw / 2) << ", " << (ry + rh / 2) << "), cv::Size(std::max(2, " << (rw / 2) << "), std::max(2, " << (rh / 2) << ")), " << angle << ", 0, 360, cv::Scalar(255), -1);\n"
           << "cv::ellipse(mask, cv::Point(" << (rx + rw / 2) << ", " << (ry + rh / 2) << "), cv::Size(std::max(1, " << ((rw / 2) * innerRatio / 100) << "), std::max(1, " << ((rh / 2) * innerRatio / 100) << ")), " << angle << ", 0, 360, cv::Scalar(0), -1);\n";
    }
    else if (shape == 3)
    {
        ss << "// 正 " << polySides << " 边形掩码\n"
           << "std::vector<cv::Point> polyPts;\n"
           << "for (int k = 0; k < " << polySides << "; ++k) {\n"
           << "    double th = (" << angle << " * 3.14159265 / 180.0 - 3.14159265 / 2.0) + (2.0 * 3.14159265 * k) / " << polySides << ";\n"
           << "    polyPts.emplace_back(" << (rx + rw / 2) << " + " << (rw / 2) << " * cos(th), " << (ry + rh / 2) << " + " << (rh / 2) << " * sin(th));\n"
           << "}\n"
           << "std::vector<std::vector<cv::Point>> ptsList = { polyPts };\n"
           << "cv::fillPoly(mask, ptsList, cv::Scalar(255));\n";
    }
    else if (shape == 4)
    {
        ss << "cv::RotatedRect rRect(cv::Point2f(" << (rx + rw / 2.0f) << "f, " << (ry + rh / 2.0f) << "f), cv::Size2f(" << rw << "f, " << rh << "f), " << angle << "f);\n"
           << "cv::Point2f pts4[4]; rRect.points(pts4);\n"
           << "std::vector<cv::Point> ptsList(4);\n"
           << "for (int k = 0; k < 4; ++k) ptsList[k] = cv::Point(pts4[k].x, pts4[k].y);\n"
           << "std::vector<std::vector<cv::Point>> polys = { ptsList };\n"
           << "cv::fillPoly(mask, polys, cv::Scalar(255));\n";
    }
    else
    {
        ss << "cv::Mat gray_" << outVar << ";\n"
           << "if (" << inVar << ".channels() == 4) { cv::cvtColor(" << inVar << ", gray_" << outVar << ", cv::COLOR_BGRA2GRAY); }\n"
           << "else if (" << inVar << ".channels() == 3) { cv::cvtColor(" << inVar << ", gray_" << outVar << ", cv::COLOR_BGR2GRAY); }\n"
           << "else { gray_" << outVar << " = " << inVar << "; }\n"
           << "cv::threshold(gray_" << outVar << ", mask, " << threshVal << ", 255, cv::THRESH_BINARY);\n";
    }

    if (action == 7)
    {
        ss << "cv::cvtColor(mask, " << outVar << ", cv::COLOR_GRAY2BGR);";
    }
    else if (action == 1)
    {
        ss << outVar << " = cv::Mat(" << inVar << ".size(), " << inVar << ".type(), cv::Scalar::all(255));\n"
           << inVar << ".copyTo(" << outVar << ", mask);";
    }
    else if (action == 2)
    {
        ss << "cv::Mat invMask; cv::bitwise_not(mask, invMask);\n"
           << outVar << " = cv::Mat::zeros(" << inVar << ".size(), " << inVar << ".type());\n"
           << inVar << ".copyTo(" << outVar << ", invMask);";
    }
    else if (action == 3)
    {
        ss << "cv::Mat localBlurred; cv::GaussianBlur(" << inVar << ", localBlurred, cv::Size(21, 21), 5.0);\n"
           << outVar << " = " << inVar << ".clone();\n"
           << "localBlurred.copyTo(" << outVar << ", mask); // 局部高斯滤波";
    }
    else if (action == 4)
    {
        ss << "cv::Mat blurred, localSharpened;\n"
           << "cv::GaussianBlur(" << inVar << ", blurred, cv::Size(0, 0), 3.0);\n"
           << "cv::addWeighted(" << inVar << ", 2.0, blurred, -1.0, 0, localSharpened);\n"
           << outVar << " = " << inVar << ".clone();\n"
           << "localSharpened.copyTo(" << outVar << ", mask);";
    }
    else if (action == 5)
    {
        ss << "cv::Mat localEnhanced;\n"
           << inVar << ".convertTo(localEnhanced, -1, 1.5, 20);\n"
           << outVar << " = " << inVar << ".clone();\n"
           << "localEnhanced.copyTo(" << outVar << ", mask);";
    }
    else if (action == 6)
    {
        ss << "cv::Mat redColor(" << inVar << ".size(), " << inVar << ".type(), cv::Scalar(0, 0, 255));\n"
           << "cv::Mat redOverlay; cv::addWeighted(" << inVar << ", 0.6, redColor, 0.4, 0, redOverlay);\n"
           << outVar << " = " << inVar << ".clone();\n"
           << "redOverlay.copyTo(" << outVar << ", mask);";
    }
    else
    {
        ss << outVar << " = cv::Mat::zeros(" << inVar << ".size(), " << inVar << ".type());\n"
           << inVar << ".copyTo(" << outVar << ", mask); // 仅提取ROI";
    }
    return ss.str();
}

std::string InteractiveMaskOp::GeneratePythonCode(const std::string& inVar, const std::string& outVar) const
{
    int shape = _params[0].GetInt();
    int action = _params[2].GetInt();
    int rx = _params[3].GetInt();
    int ry = _params[4].GetInt();
    int rw = _params[5].GetInt();
    int rh = _params[6].GetInt();
    int threshVal = _params[7].GetInt();
    int polySides = (_params.size() > 9) ? _params[9].GetInt() : 6;
    int innerRatio = (_params.size() > 10) ? _params[10].GetInt() : 50;
    int angle = (_params.size() > 11) ? _params[11].GetInt() : 0;

    std::stringstream ss;
    ss << "# 交互式掩码创建与局部作用运算\n"
       << "h_m, w_m = " << inVar << ".shape[:2]\n"
       << "mask = np.zeros((h_m, w_m), dtype=np.uint8)\n";
    if (shape == 0)
    {
        ss << "x1, y1 = max(0, " << rx << "), max(0, " << ry << ")\n"
           << "x2, y2 = min(w_m, " << (rx + rw) << "), min(h_m, " << (ry + rh) << ")\n"
           << "if x2 > x1 and y2 > y1:\n"
           << "    mask[y1:y2, x1:x2] = 255\n";
    }
    else if (shape == 1)
    {
        ss << "cv2.ellipse(mask, (" << (rx + rw / 2) << ", " << (ry + rh / 2) << "), (max(1, " << (rw / 2) << "), max(1, " << (rh / 2) << ")), " << angle << ", 0, 360, 255, -1)\n";
    }
    else if (shape == 2)
    {
        ss << "cv2.ellipse(mask, (" << (rx + rw / 2) << ", " << (ry + rh / 2) << "), (max(2, " << (rw / 2) << "), max(2, " << (rh / 2) << ")), " << angle << ", 0, 360, 255, -1)\n"
           << "cv2.ellipse(mask, (" << (rx + rw / 2) << ", " << (ry + rh / 2) << "), (max(1, " << ((rw / 2) * innerRatio / 100) << "), max(1, " << ((rh / 2) * innerRatio / 100) << ")), " << angle << ", 0, 360, 0, -1)\n";
    }
    else if (shape == 3)
    {
        ss << "poly_pts = []\n"
           << "for k in range(" << polySides << "):\n"
           << "    th = (" << angle << " * np.pi / 180.0 - np.pi / 2.0) + (2.0 * np.pi * k) / " << polySides << "\n"
           << "    poly_pts.append([" << (rx + rw / 2) << " + " << (rw / 2) << " * np.cos(th), " << (ry + rh / 2) << " + " << (rh / 2) << " * np.sin(th)])\n"
           << "cv2.fillPoly(mask, [np.array(poly_pts, dtype=np.int32)], 255)\n";
    }
    else if (shape == 4)
    {
        ss << "box_pts = cv2.boxPoints(((" << (rx + rw / 2.0) << ", " << (ry + rh / 2.0) << "), (" << rw << ", " << rh << "), " << angle << "))\n"
           << "cv2.fillPoly(mask, [box_pts.astype(np.int32)], 255)\n";
    }
    else
    {
        ss << "gray_m = " << inVar << " if len(" << inVar << ".shape) == 2 else cv2.cvtColor(" << inVar << ", cv2.COLOR_BGR2GRAY)\n"
           << "_, mask = cv2.threshold(gray_m, " << threshVal << ", 255, cv2.THRESH_BINARY)\n";
    }

    if (action == 7)
    {
        ss << outVar << " = cv2.cvtColor(mask, cv2.COLOR_GRAY2BGR)";
    }
    else if (action == 1)
    {
        ss << outVar << " = np.full_like(" << inVar << ", 255)\n"
           << outVar << "[mask > 0] = " << inVar << "[mask > 0]";
    }
    else if (action == 2)
    {
        ss << outVar << " = np.zeros_like(" << inVar << ")\n"
           << outVar << "[mask == 0] = " << inVar << "[mask == 0]";
    }
    else if (action == 3)
    {
        ss << "_blurred = cv2.GaussianBlur(" << inVar << ", (21, 21), 5.0)\n"
           << outVar << " = " << inVar << ".copy()\n"
           << outVar << "[mask > 0] = _blurred[mask > 0]";
    }
    else if (action == 4)
    {
        ss << "_blurred = cv2.GaussianBlur(" << inVar << ", (0, 0), 3.0)\n"
           << "_sharp = cv2.addWeighted(" << inVar << ", 2.0, _blurred, -1.0, 0)\n"
           << outVar << " = " << inVar << ".copy()\n"
           << outVar << "[mask > 0] = _sharp[mask > 0]";
    }
    else if (action == 5)
    {
        ss << "_enh = cv2.convertScaleAbs(" << inVar << ", alpha=1.5, beta=20)\n"
           << outVar << " = " << inVar << ".copy()\n"
           << outVar << "[mask > 0] = _enh[mask > 0]";
    }
    else if (action == 6)
    {
        ss << "_red = np.zeros_like(" << inVar << ")\n"
           << "if len(_red.shape) == 3: _red[:, :, 2] = 255\n"
           << "_overlay = cv2.addWeighted(" << inVar << ", 0.6, _red, 0.4, 0)\n"
           << outVar << " = " << inVar << ".copy()\n"
           << outVar << "[mask > 0] = _overlay[mask > 0]";
    }
    else
    {
        ss << outVar << " = np.zeros_like(" << inVar << ")\n"
           << outVar << "[mask > 0] = " << inVar << "[mask > 0]";
    }
    return ss.str();
}
