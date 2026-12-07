#include "ImageViewer.h"
#include "ui_ImageViewer.h"
#include "../utils/IconUtils.h"
#include "../utils/Logger.h"
#include <QGraphicsRectItem>
#include <QWheelEvent>
#include <QMouseEvent>
#include <QScrollBar>
#include <QTimer>
#include <algorithm>
#include <cmath>

ImageViewer::ImageViewer(QWidget* parent)
    : QWidget(parent)
    , ui(new Ui::ImageViewer)
{
    ui->setupUi(this);

    // 1. 设置主布局 Stretch，确保 viewSplitter 充满所有可用区域，取消图像显示宽高上限限制
    setMinimumWidth(0);
    setMaximumWidth(QWIDGETSIZE_MAX);
    ui->verticalLayout->setStretch(0, 0); // 顶部工具栏高度固定
    ui->verticalLayout->setStretch(1, 1); // 视口 Splitter 占满全部剩余空间
    ui->verticalLayout->setStretch(2, 0); // 底部状态栏高度固定

    // 底部状态栏分为两行完整显示，并采用 Ignored + 等宽数字字体防抖防挤压
    ui->statusFrame->setMinimumWidth(0);
    if (ui->statusLayout)
    {
        ui->statusLayout->setStretch(0, 0);
        ui->statusLayout->setStretch(1, 0);
    }
    ui->lblPixelProbe->setMinimumWidth(0);
    ui->lblPixelProbe->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    ui->lblImageInfo->setMinimumWidth(0);
    ui->lblImageInfo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    QFont probeFont = ui->lblPixelProbe->font();
    probeFont.setFamilies({ "Consolas", "Microsoft YaHei UI", "monospace" });
    probeFont.setFixedPitch(true);
    ui->lblPixelProbe->setFont(probeFont);
    ui->lblImageInfo->setFont(probeFont);

    ui->viewSplitter->setChildrenCollapsible(false);
    ui->viewSplitter->setStretchFactor(0, 1);
    ui->viewSplitter->setStretchFactor(1, 1);

    // 2. 初始化处理图视口场景 (主视口)
    _scene = new QGraphicsScene(this);
    _pixmapItem = new QGraphicsPixmapItem();
    _scene->addItem(_pixmapItem);
    ui->graphicsView->setScene(_scene);

    // 3. 初始化原图独立视口场景
    _sceneSource = new QGraphicsScene(this);
    _pixmapItemSource = new QGraphicsPixmapItem();
    _sceneSource->addItem(_pixmapItemSource);
    ui->viewSource->setScene(_sceneSource);

    // 初始化测线矢量图元 (置于主处理图场景顶层)
    _profileLineItem = new QGraphicsPathItem();
    _profileLineItem->setZValue(100);
    _profileLineItem->setVisible(false);
    _scene->addItem(_profileLineItem);

    _startHandleItem = new QGraphicsEllipseItem(-5, -5, 10, 10);
    _startHandleItem->setPen(QPen(QColor(0, 255, 255), 2));
    _startHandleItem->setBrush(QBrush(QColor(0, 200, 255, 180)));
    _startHandleItem->setZValue(101);
    _startHandleItem->setVisible(false);
    _scene->addItem(_startHandleItem);

    _endHandleItem = new QGraphicsEllipseItem(-5, -5, 10, 10);
    _endHandleItem->setPen(QPen(QColor(255, 128, 0), 2));
    _endHandleItem->setBrush(QBrush(QColor(255, 100, 0, 180)));
    _endHandleItem->setZValue(101);
    _endHandleItem->setVisible(false);
    _scene->addItem(_endHandleItem);

    _profileTextItem = new QGraphicsTextItem();
    _profileTextItem->setDefaultTextColor(QColor(255, 255, 0));
    QFont font("Segoe UI", 9, QFont::Bold);
    _profileTextItem->setFont(font);
    _profileTextItem->setZValue(102);
    _profileTextItem->setVisible(false);
    _scene->addItem(_profileTextItem);

    _roiDraftItem = new QGraphicsPathItem();
    _roiDraftItem->setZValue(110);
    _roiDraftItem->setVisible(false);
    _scene->addItem(_roiDraftItem);

    // 视口抗锯齿与事件追踪
    ui->graphicsView->setRenderHint(QPainter::Antialiasing, true);
    ui->graphicsView->setRenderHint(QPainter::SmoothPixmapTransform, true);
    ui->graphicsView->viewport()->installEventFilter(this);
    ui->graphicsView->setMouseTracking(true);

    ui->viewSource->setRenderHint(QPainter::Antialiasing, true);
    ui->viewSource->setRenderHint(QPainter::SmoothPixmapTransform, true);
    ui->viewSource->viewport()->installEventFilter(this);
    ui->viewSource->setMouseTracking(true);

    _lastActiveView = ui->graphicsView;

    // 初始界面状态 (单图模式)
    ui->containerSource->setVisible(false);
    ui->lblTitleProcessed->setVisible(false);
    ui->sliderSplitPos->setVisible(false);
    ui->btnSyncViews->setVisible(false);

    // 默认开启同步联动
    _isSyncViews = true;
    ui->btnSyncViews->setChecked(true);

    // 为顶部工具栏配置高对比度直观矢量图标（仅显示图标，悬停显示功能文字）
    const QSize toolIconSz(20, 20);
    ui->btnZoomIn->setIcon(IconUtils::CreateZoomInIcon());
    ui->btnZoomIn->setIconSize(toolIconSz);
    ui->btnZoomOut->setIcon(IconUtils::CreateZoomOutIcon());
    ui->btnZoomOut->setIconSize(toolIconSz);
    ui->btnZoomFit->setIcon(IconUtils::CreateZoomFitIcon());
    ui->btnZoomFit->setIconSize(toolIconSz);
    ui->btnZoomOriginal->setIcon(IconUtils::CreateZoomOriginalIcon());
    ui->btnZoomOriginal->setIconSize(toolIconSz);
    ui->btnSyncViews->setIcon(IconUtils::CreateSyncViewsIcon());
    ui->btnSyncViews->setIconSize(toolIconSz);

    connect(ui->btnZoomIn, &QToolButton::clicked, this, &ImageViewer::ZoomIn);
    connect(ui->btnZoomOut, &QToolButton::clicked, this, &ImageViewer::ZoomOut);
    connect(ui->btnZoomFit, &QToolButton::clicked, this, &ImageViewer::ZoomFit);
    connect(ui->btnZoomOriginal, &QToolButton::clicked, this, &ImageViewer::ZoomOriginal);

    connect(ui->comboCompareMode, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &ImageViewer::OnCompareModeChanged);
    connect(ui->sliderSplitPos, &QSlider::valueChanged, this, &ImageViewer::OnSplitSliderChanged);
    connect(ui->btnSyncViews, &QToolButton::toggled, this, &ImageViewer::OnSyncViewsToggled);

    // 监听滚动条联动同步
    auto syncScrollbars = [this](QGraphicsView* from, QGraphicsView* to) {
        if (!_isSyncViews || _isSyncing || !from || !to) return;
        _isSyncing = true;
        to->horizontalScrollBar()->setValue(from->horizontalScrollBar()->value());
        to->verticalScrollBar()->setValue(from->verticalScrollBar()->value());
        _isSyncing = false;
    };

    connect(ui->graphicsView->horizontalScrollBar(), &QScrollBar::valueChanged, this, [=]() {
        syncScrollbars(ui->graphicsView, ui->viewSource);
    });
    connect(ui->graphicsView->verticalScrollBar(), &QScrollBar::valueChanged, this, [=]() {
        syncScrollbars(ui->graphicsView, ui->viewSource);
    });
    connect(ui->viewSource->horizontalScrollBar(), &QScrollBar::valueChanged, this, [=]() {
        syncScrollbars(ui->viewSource, ui->graphicsView);
    });
    connect(ui->viewSource->verticalScrollBar(), &QScrollBar::valueChanged, this, [=]() {
        syncScrollbars(ui->viewSource, ui->graphicsView);
    });
}

ImageViewer::~ImageViewer()
{
    delete ui;
}

void ImageViewer::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    QTimer::singleShot(50, this, [this]() {
        if (_compareMode == ViewCompareMode::SideBySide || _compareMode == ViewCompareMode::TopBottom)
        {
            int total = (_compareMode == ViewCompareMode::SideBySide) ? ui->viewSplitter->width() : ui->viewSplitter->height();
            if (total > 0)
            {
                ui->viewSplitter->setSizes({ total / 2, total / 2 });
            }
        }
        ZoomFit();
    });
}

void ImageViewer::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    if (_compareMode == ViewCompareMode::SideBySide || _compareMode == ViewCompareMode::TopBottom)
    {
        int total = (_compareMode == ViewCompareMode::SideBySide) ? ui->viewSplitter->width() : ui->viewSplitter->height();
        if (total > 100)
        {
            ui->viewSplitter->setSizes({ total / 2, total / 2 });
        }
    }
}

void ImageViewer::SetImage(const cv::Mat& processedMat, const cv::Mat& originalMat)
{
    _currentProcessedMat = processedMat;
    if (!originalMat.empty())
    {
        _currentOriginalMat = originalMat;
    }
    else if (_currentOriginalMat.empty() && !processedMat.empty())
    {
        _currentOriginalMat = processedMat.clone();
    }

    RenderDisplay();
    emit ImageUpdated(_currentProcessedMat);

    if (!_currentProcessedMat.empty())
    {
        QString info = QString("分辨率: %1x%2 | 通道: %3 | 类型: %4")
            .arg(_currentProcessedMat.cols)
            .arg(_currentProcessedMat.rows)
            .arg(_currentProcessedMat.channels())
            .arg(MatUtils::GetMatTypeString(_currentProcessedMat));
        ui->lblImageInfo->setText(info);
    }

    if (_isLineProfileMode && _hasValidProfileLine)
    {
        CalculateAndEmitLineProfile();
    }
}

void ImageViewer::OnCompareModeChanged(int index)
{
    _compareMode = static_cast<ViewCompareMode>(index);
    ui->sliderSplitPos->setVisible(_compareMode == ViewCompareMode::SplitSlider);
    ui->btnSyncViews->setVisible(_compareMode == ViewCompareMode::SideBySide || _compareMode == ViewCompareMode::TopBottom);

    // 对比模式下默认开启同步联动
    if (_compareMode == ViewCompareMode::SideBySide || _compareMode == ViewCompareMode::TopBottom)
    {
        _isSyncViews = true;
        ui->btnSyncViews->setChecked(true);
    }

    RenderDisplay();

    if (_compareMode == ViewCompareMode::SideBySide || _compareMode == ViewCompareMode::TopBottom)
    {
        // 默认左右/上下各占 50%
        int total = (_compareMode == ViewCompareMode::SideBySide) ? ui->viewSplitter->width() : ui->viewSplitter->height();
        if (total <= 0)
        {
            total = (_compareMode == ViewCompareMode::SideBySide) ? 800 : 500;
        }
        ui->viewSplitter->setSizes({ total / 2, total / 2 });

        QTimer::singleShot(50, this, [this]() {
            int curTotal = (_compareMode == ViewCompareMode::SideBySide) ? ui->viewSplitter->width() : ui->viewSplitter->height();
            if (curTotal > 0)
            {
                ui->viewSplitter->setSizes({ curTotal / 2, curTotal / 2 });
            }
            ZoomFit();
            if (_isSyncViews)
            {
                SyncViewportState(ui->graphicsView, ui->viewSource);
            }
        });
    }
}

void ImageViewer::OnSplitSliderChanged(int value)
{
    _splitPercent = value;
    if (_compareMode == ViewCompareMode::SplitSlider)
    {
        RenderDisplay();
    }
}

void ImageViewer::OnSyncViewsToggled(bool checked)
{
    _isSyncViews = checked;
    if (_isSyncViews && (_compareMode == ViewCompareMode::SideBySide || _compareMode == ViewCompareMode::TopBottom))
    {
        SyncViewportState(ui->graphicsView, ui->viewSource);
    }
}

void ImageViewer::RenderDisplay()
{
    if (_currentProcessedMat.empty())
    {
        _pixmapItem->setPixmap(QPixmap());
        if (_pixmapItemSource) _pixmapItemSource->setPixmap(QPixmap());
        return;
    }

    if (_compareMode == ViewCompareMode::SplitSlider && !_currentOriginalMat.empty() &&
        _currentOriginalMat.size() == _currentProcessedMat.size())
    {
        // 1. 卷帘分屏模式 (单视口混合)
        ui->containerSource->setVisible(false);
        ui->containerProcessed->setVisible(true);
        ui->lblTitleProcessed->setVisible(false);

        cv::Mat origBGR, procBGR;
        if (_currentOriginalMat.channels() == 1) cv::cvtColor(_currentOriginalMat, origBGR, cv::COLOR_GRAY2BGR);
        else origBGR = _currentOriginalMat;

        if (_currentProcessedMat.channels() == 1) cv::cvtColor(_currentProcessedMat, procBGR, cv::COLOR_GRAY2BGR);
        else procBGR = _currentProcessedMat;

        cv::Mat displayMat = procBGR.clone();
        int splitCol = (procBGR.cols * _splitPercent) / 100;
        if (splitCol > 0 && splitCol < procBGR.cols)
        {
            cv::Rect leftRoi(0, 0, splitCol, procBGR.rows);
            origBGR(leftRoi).copyTo(displayMat(leftRoi));
            cv::line(displayMat, cv::Point(splitCol, 0), cv::Point(splitCol, procBGR.rows), cv::Scalar(0, 255, 255), 2);
        }

        QImage qimg = MatUtils::MatToQImage(displayMat);
        _pixmapItem->setPixmap(QPixmap::fromImage(qimg));
        _scene->setSceneRect(_pixmapItem->boundingRect());
    }
    else if (_compareMode == ViewCompareMode::SideBySide || _compareMode == ViewCompareMode::TopBottom)
    {
        // 2 & 3. 左右/上下 独立双视口模式
        ui->viewSplitter->setOrientation((_compareMode == ViewCompareMode::SideBySide) ? Qt::Horizontal : Qt::Vertical);
        ui->containerSource->setVisible(true);
        ui->containerProcessed->setVisible(true);
        ui->lblTitleSource->setVisible(true);
        ui->lblTitleProcessed->setVisible(true);

        // 渲染左侧原图
        if (!_currentOriginalMat.empty())
        {
            QImage origQImg = MatUtils::MatToQImage(_currentOriginalMat);
            _pixmapItemSource->setPixmap(QPixmap::fromImage(origQImg));
            _sceneSource->setSceneRect(_pixmapItemSource->boundingRect());
        }

        // 渲染右侧处理图
        QImage procQImg = MatUtils::MatToQImage(_currentProcessedMat);
        _pixmapItem->setPixmap(QPixmap::fromImage(procQImg));
        _scene->setSceneRect(_pixmapItem->boundingRect());
    }
    else
    {
        // 4. 单图标准显示模式
        ui->containerSource->setVisible(false);
        ui->containerProcessed->setVisible(true);
        ui->lblTitleProcessed->setVisible(false);

        QImage qimg = MatUtils::MatToQImage(_currentProcessedMat);
        _pixmapItem->setPixmap(QPixmap::fromImage(qimg));
        _scene->setSceneRect(_pixmapItem->boundingRect());
    }
}

void ImageViewer::ZoomInView(QGraphicsView* view, double& scale)
{
    if (!view) return;
    scale *= 1.25;
    view->scale(1.25, 1.25);
    UpdateZoomLabel();
    if (view == ui->graphicsView && !_roiOverlayList.empty())
    {
        RenderRoisOverlay();
    }
}

void ImageViewer::ZoomOutView(QGraphicsView* view, double& scale)
{
    if (!view) return;
    scale *= 0.8;
    view->scale(0.8, 0.8);
    UpdateZoomLabel();
    if (view == ui->graphicsView && !_roiOverlayList.empty())
    {
        RenderRoisOverlay();
    }
}

void ImageViewer::ZoomFitView(QGraphicsView* view, QGraphicsPixmapItem* item, double& scale)
{
    if (!view || !item || item->pixmap().isNull()) return;
    view->setSceneRect(item->boundingRect());
    view->fitInView(item, Qt::KeepAspectRatio);
    scale = view->transform().m11();
    UpdateZoomLabel();
    if (view == ui->graphicsView && !_roiOverlayList.empty())
    {
        RenderRoisOverlay();
    }
}

void ImageViewer::ZoomOriginalView(QGraphicsView* view, double& scale)
{
    if (!view) return;
    view->resetTransform();
    scale = 1.0;
    UpdateZoomLabel();
    if (view == ui->graphicsView && !_roiOverlayList.empty())
    {
        RenderRoisOverlay();
    }
}

void ImageViewer::SyncViewportState(QGraphicsView* sourceView, QGraphicsView* targetView)
{
    if (!sourceView || !targetView || _isSyncing) return;
    _isSyncing = true;
    targetView->setTransform(sourceView->transform());
    targetView->horizontalScrollBar()->setValue(sourceView->horizontalScrollBar()->value());
    targetView->verticalScrollBar()->setValue(sourceView->verticalScrollBar()->value());
    _scaleFactorSource = sourceView->transform().m11();
    _scaleFactor = _scaleFactorSource;
    UpdateZoomLabel();
    _isSyncing = false;
}

void ImageViewer::ZoomIn()
{
    if (_compareMode == ViewCompareMode::SideBySide || _compareMode == ViewCompareMode::TopBottom)
    {
        if (_isSyncViews)
        {
            ZoomInView(ui->graphicsView, _scaleFactor);
            SyncViewportState(ui->graphicsView, ui->viewSource);
        }
        else if (_lastActiveView == ui->viewSource)
        {
            ZoomInView(ui->viewSource, _scaleFactorSource);
        }
        else
        {
            ZoomInView(ui->graphicsView, _scaleFactor);
        }
    }
    else
    {
        ZoomInView(ui->graphicsView, _scaleFactor);
    }
}

void ImageViewer::ZoomOut()
{
    if (_compareMode == ViewCompareMode::SideBySide || _compareMode == ViewCompareMode::TopBottom)
    {
        if (_isSyncViews)
        {
            ZoomOutView(ui->graphicsView, _scaleFactor);
            SyncViewportState(ui->graphicsView, ui->viewSource);
        }
        else if (_lastActiveView == ui->viewSource)
        {
            ZoomOutView(ui->viewSource, _scaleFactorSource);
        }
        else
        {
            ZoomOutView(ui->graphicsView, _scaleFactor);
        }
    }
    else
    {
        ZoomOutView(ui->graphicsView, _scaleFactor);
    }
}

void ImageViewer::ZoomFit()
{
    if (_compareMode == ViewCompareMode::SideBySide || _compareMode == ViewCompareMode::TopBottom)
    {
        ZoomFitView(ui->viewSource, _pixmapItemSource, _scaleFactorSource);
        ZoomFitView(ui->graphicsView, _pixmapItem, _scaleFactor);
        if (_isSyncViews)
        {
            SyncViewportState(ui->graphicsView, ui->viewSource);
        }
    }
    else
    {
        ZoomFitView(ui->graphicsView, _pixmapItem, _scaleFactor);
    }
}

void ImageViewer::ZoomOriginal()
{
    if (_compareMode == ViewCompareMode::SideBySide || _compareMode == ViewCompareMode::TopBottom)
    {
        ZoomOriginalView(ui->viewSource, _scaleFactorSource);
        ZoomOriginalView(ui->graphicsView, _scaleFactor);
    }
    else
    {
        ZoomOriginalView(ui->graphicsView, _scaleFactor);
    }
}

void ImageViewer::UpdateZoomLabel()
{
    double curScale = (_lastActiveView == ui->viewSource) ? _scaleFactorSource : _scaleFactor;
    int percent = static_cast<int>(curScale * 100);
    ui->lblZoomPercent->setText(QString("%1%").arg(percent));
}

bool ImageViewer::eventFilter(QObject* watched, QEvent* event)
{
    QGraphicsView* targetView = nullptr;
    QGraphicsView* otherView = nullptr;
    double* targetScale = nullptr;

    if (watched == ui->graphicsView->viewport())
    {
        targetView = ui->graphicsView;
        otherView = ui->viewSource;
        targetScale = &_scaleFactor;
        _lastActiveView = ui->graphicsView;
    }
    else if (watched == ui->viewSource->viewport())
    {
        targetView = ui->viewSource;
        otherView = ui->graphicsView;
        targetScale = &_scaleFactorSource;
        _lastActiveView = ui->viewSource;
    }

    if (targetView)
    {
        if (event->type() == QEvent::Wheel)
        {
            auto* wheelEvent = static_cast<QWheelEvent*>(event);
            if (wheelEvent->angleDelta().y() > 0)
            {
                ZoomInView(targetView, *targetScale);
            }
            else
            {
                ZoomOutView(targetView, *targetScale);
            }

            if (_isSyncViews && otherView && (_compareMode == ViewCompareMode::SideBySide || _compareMode == ViewCompareMode::TopBottom))
            {
                SyncViewportState(targetView, otherView);
            }
            return true;
        }
        else if (event->type() == QEvent::MouseButtonPress)
        {
            auto* mouseEvent = static_cast<QMouseEvent*>(event);
            QPointF scenePos = targetView->mapToScene(mouseEvent->pos());

            if (targetView == ui->graphicsView && _isRoiDrawMode)
            {
                if (_drawShape == RoiShapeType::Polygon)
                {
                    if (mouseEvent->button() == Qt::LeftButton)
                    {
                        _polygonDraftPts.emplace_back(scenePos.x(), scenePos.y());
                        _roiCurrentPt = scenePos;
                        UpdateRoiDraftVisual();
                        return true;
                    }
                    else if (mouseEvent->button() == Qt::RightButton)
                    {
                        if (_polygonDraftPts.size() >= 3)
                        {
                            RoiRegion created = BuildDrawnRoi();
                            StopRoiDrawing();
                            emit RoiDrawCompleted(created);
                        }
                        else
                        {
                            StopRoiDrawing();
                        }
                        return true;
                    }
                }
                else if (mouseEvent->button() == Qt::LeftButton)
                {
                    _isDraggingNewRoi = true;
                    _roiStartPt = scenePos;
                    _roiCurrentPt = scenePos;
                    UpdateRoiDraftVisual();
                    return true;
                }
                else if (mouseEvent->button() == Qt::RightButton)
                {
                    StopRoiDrawing();
                    return true;
                }
            }

            if (targetView == ui->graphicsView && !_isLineProfileMode && _roiEditable &&
                !_roiOverlayList.empty() && mouseEvent->button() == Qt::LeftButton)
            {
                int hitIdx = -1;
                RoiDragMode hitMode = RoiDragMode::None;
                int hitVertex = -1;
                if (HitTestRoiInteraction(scenePos, hitIdx, hitMode, hitVertex))
                {
                    _roiDragIndex = hitIdx;
                    _roiDragMode = hitMode;
                    _roiDragVertexIndex = hitVertex;
                    _roiDragStartPt = scenePos;
                    _roiDragOriginalShape = _roiOverlayList[hitIdx].Shape;
                    _roiDragStartDisp = GetDisplayRoi(hitIdx);

                    ui->graphicsView->setDragMode(QGraphicsView::NoDrag);
                    ui->graphicsView->viewport()->setCursor(GetCursorForRoiDragMode(_roiDragStartDisp, hitMode));
                    RenderRoisOverlay();
                    return true;
                }
            }

            if (targetView == ui->graphicsView && _isLineProfileMode && mouseEvent->button() == Qt::LeftButton)
            {
                if (_hasValidProfileLine)
                {
                    double distStart = QLineF(scenePos, _profileStartPt).length();
                    double distEnd = QLineF(scenePos, _profileEndPt).length();
                    if (distStart <= 12.0)
                    {
                        _dragHandle = 1;
                        return true;
                    }
                    else if (distEnd <= 12.0)
                    {
                        _dragHandle = 2;
                        return true;
                    }
                }

                _isDrawingLine = true;
                _dragHandle = 2;
                _profileStartPt = scenePos;
                _profileEndPt = scenePos;
                _hasValidProfileLine = true;
                UpdateProfileLineVisual();
                return true;
            }
        }
        else if (event->type() == QEvent::MouseButtonDblClick)
        {
            if (targetView == ui->graphicsView && _isRoiDrawMode && _drawShape == RoiShapeType::Polygon)
            {
                if (_polygonDraftPts.size() >= 3)
                {
                    RoiRegion created = BuildDrawnRoi();
                    StopRoiDrawing();
                    emit RoiDrawCompleted(created);
                }
                return true;
            }
        }
        else if (event->type() == QEvent::MouseMove)
        {
            auto* mouseEvent = static_cast<QMouseEvent*>(event);
            QPointF scenePos = targetView->mapToScene(mouseEvent->pos());

            if (targetView == ui->graphicsView && _isRoiDrawMode)
            {
                if (_isDraggingNewRoi || (_drawShape == RoiShapeType::Polygon && !_polygonDraftPts.empty()))
                {
                    _roiCurrentPt = scenePos;
                    UpdateRoiDraftVisual();
                    return true;
                }
            }

            if (targetView == ui->graphicsView && _roiDragIndex >= 0 &&
                _roiDragIndex < static_cast<int>(_roiOverlayList.size()))
            {
                ApplyRoiDragAtScenePos(scenePos);
                return true;
            }

            if (targetView == ui->graphicsView && !_isRoiDrawMode && !_isLineProfileMode &&
                _roiEditable && !_roiOverlayList.empty())
            {
                UpdateRoiHoverState(scenePos);
            }

            if (targetView == ui->graphicsView && _isLineProfileMode)
            {
                if (_isDrawingLine || _dragHandle != 0)
                {
                    if (_dragHandle == 1)
                    {
                        _profileStartPt = scenePos;
                    }
                    else if (_dragHandle == 2)
                    {
                        _profileEndPt = scenePos;
                    }
                    UpdateProfileLineVisual();
                    CalculateAndEmitLineProfile();
                    return true;
                }
            }

            HandleMouseMove(targetView, scenePos);
        }
        else if (event->type() == QEvent::MouseButtonRelease)
        {
            auto* mouseEvent = static_cast<QMouseEvent*>(event);
            if (targetView == ui->graphicsView && _isRoiDrawMode && _isDraggingNewRoi &&
                mouseEvent->button() == Qt::LeftButton && _drawShape != RoiShapeType::Polygon)
            {
                _roiCurrentPt = targetView->mapToScene(mouseEvent->pos());
                _isDraggingNewRoi = false;
                RoiRegion created = BuildDrawnRoi();
                StopRoiDrawing();
                if (created.Width >= 6.0 || created.OuterRadius >= 5.0)
                {
                    emit RoiDrawCompleted(created);
                }
                return true;
            }

            if (targetView == ui->graphicsView && _roiDragIndex >= 0 && mouseEvent->button() == Qt::LeftButton)
            {
                const int editedIdx = _roiDragIndex;
                _roiDragIndex = -1;
                _roiDragMode = RoiDragMode::None;
                _roiDragVertexIndex = -1;
                ui->graphicsView->setDragMode(_isLineProfileMode ? QGraphicsView::NoDrag : QGraphicsView::ScrollHandDrag);
                UpdateRoiHoverState(targetView->mapToScene(mouseEvent->pos()));
                RenderRoisOverlay();
                if (editedIdx >= 0 && editedIdx < static_cast<int>(_roiOverlayList.size()))
                {
                    const RoiRegion& r = _roiOverlayList[editedIdx];
                    Logger::Info(
                        "ImageViewer",
                        "手动调整 ROI [" + r.Name + "] -> 中心(" +
                            std::to_string(static_cast<int>(std::round(r.Center.x))) + "," +
                            std::to_string(static_cast<int>(std::round(r.Center.y))) + ")");
                }
                emit RoisUpdated(_roiOverlayList);
                return true;
            }

            if (targetView == ui->graphicsView && _isLineProfileMode && mouseEvent->button() == Qt::LeftButton)
            {
                if (_isDrawingLine || _dragHandle != 0)
                {
                    _isDrawingLine = false;
                    _dragHandle = 0;
                    UpdateProfileLineVisual();
                    CalculateAndEmitLineProfile();
                    return true;
                }
            }
        }
    }

    return QWidget::eventFilter(watched, event);
}

void ImageViewer::SetLineProfileActive(bool active)
{
    _isLineProfileMode = active;
    emit LineProfileModeChanged(active);

    if (active)
    {
        ui->graphicsView->setDragMode(QGraphicsView::NoDrag);
        ui->graphicsView->viewport()->setCursor(Qt::CrossCursor);

        if (!_hasValidProfileLine && !_currentProcessedMat.empty())
        {
            int w = _currentProcessedMat.cols;
            int h = _currentProcessedMat.rows;
            _profileStartPt = QPointF(w * 0.2, h * 0.5);
            _profileEndPt = QPointF(w * 0.8, h * 0.5);
            _hasValidProfileLine = true;
        }

        UpdateProfileLineVisual();
        CalculateAndEmitLineProfile();
    }
    else
    {
        ui->graphicsView->setDragMode(QGraphicsView::ScrollHandDrag);
        ui->graphicsView->viewport()->setCursor(Qt::ArrowCursor);
        _profileLineItem->setVisible(false);
        _startHandleItem->setVisible(false);
        _endHandleItem->setVisible(false);
        _profileTextItem->setVisible(false);
    }
}

void ImageViewer::UpdateProfileLineVisual()
{
    if (!_hasValidProfileLine || !_isLineProfileMode)
    {
        _profileLineItem->setVisible(false);
        _startHandleItem->setVisible(false);
        _endHandleItem->setVisible(false);
        _profileTextItem->setVisible(false);
        return;
    }

    _profileLineItem->setVisible(true);
    _startHandleItem->setVisible(true);
    _endHandleItem->setVisible(true);
    _profileTextItem->setVisible(true);

    QPainterPath path;
    path.moveTo(_profileStartPt);
    path.lineTo(_profileEndPt);
    _profileLineItem->setPath(path);

    QPen pen(QColor(0, 255, 255, 220), 2.0, Qt::DashLine, Qt::RoundCap);
    _profileLineItem->setPen(pen);

    _startHandleItem->setPos(_profileStartPt);
    _endHandleItem->setPos(_profileEndPt);

    double len = QLineF(_profileStartPt, _profileEndPt).length();
    QPointF midPt = (_profileStartPt + _profileEndPt) / 2.0;
    _profileTextItem->setPlainText(QString("📏 L: %1 px").arg(QString::number(len, 'f', 1)));
    _profileTextItem->setPos(midPt + QPointF(8, -20));
}

void ImageViewer::CalculateAndEmitLineProfile()
{
    if (_currentProcessedMat.empty() || !_hasValidProfileLine)
    {
        return;
    }

    LineProfileData data;
    data.startPoint = _profileStartPt;
    data.endPoint = _profileEndPt;

    double dx = _profileEndPt.x() - _profileStartPt.x();
    double dy = _profileEndPt.y() - _profileStartPt.y();
    data.lengthPx = std::sqrt(dx * dx + dy * dy);

    int numSamples = std::max(2, static_cast<int>(std::round(data.lengthPx)));
    data.samplePositions.resize(numSamples);
    data.grayValues.resize(numSamples);
    data.gradientValues.resize(numSamples, 0.0f);

    bool is3Channel = (_currentProcessedMat.channels() == 3);
    data.hasRgb = is3Channel;
    if (is3Channel)
    {
        data.bValues.resize(numSamples);
        data.gValues.resize(numSamples);
        data.rValues.resize(numSamples);
    }

    for (int i = 0; i < numSamples; ++i)
    {
        double t = (numSamples > 1) ? (static_cast<double>(i) / (numSamples - 1)) : 0.0;
        double curX = _profileStartPt.x() + t * dx;
        double curY = _profileStartPt.y() + t * dy;

        data.samplePositions[i] = static_cast<float>(t * data.lengthPx);

        int x0 = std::clamp(static_cast<int>(std::floor(curX)), 0, _currentProcessedMat.cols - 1);
        int x1 = std::clamp(x0 + 1, 0, _currentProcessedMat.cols - 1);
        int y0 = std::clamp(static_cast<int>(std::floor(curY)), 0, _currentProcessedMat.rows - 1);
        int y1 = std::clamp(y0 + 1, 0, _currentProcessedMat.rows - 1);

        double fx = curX - x0;
        double fy = curY - y0;

        if (is3Channel)
        {
            auto p00 = _currentProcessedMat.at<cv::Vec3b>(y0, x0);
            auto p01 = _currentProcessedMat.at<cv::Vec3b>(y0, x1);
            auto p10 = _currentProcessedMat.at<cv::Vec3b>(y1, x0);
            auto p11 = _currentProcessedMat.at<cv::Vec3b>(y1, x1);

            float b = static_cast<float>((1 - fx) * (1 - fy) * p00[0] + fx * (1 - fy) * p01[0] + (1 - fx) * fy * p10[0] + fx * fy * p11[0]);
            float g = static_cast<float>((1 - fx) * (1 - fy) * p00[1] + fx * (1 - fy) * p01[1] + (1 - fx) * fy * p10[1] + fx * fy * p11[1]);
            float r = static_cast<float>((1 - fx) * (1 - fy) * p00[2] + fx * (1 - fy) * p01[2] + (1 - fx) * fy * p10[2] + fx * fy * p11[2]);

            data.bValues[i] = b;
            data.gValues[i] = g;
            data.rValues[i] = r;
            data.grayValues[i] = 0.114f * b + 0.587f * g + 0.299f * r;
        }
        else
        {
            float v00 = _currentProcessedMat.at<uchar>(y0, x0);
            float v01 = _currentProcessedMat.at<uchar>(y0, x1);
            float v10 = _currentProcessedMat.at<uchar>(y1, x0);
            float v11 = _currentProcessedMat.at<uchar>(y1, x1);

            float val = static_cast<float>((1 - fx) * (1 - fy) * v00 + fx * (1 - fy) * v01 + (1 - fx) * fy * v10 + fx * fy * v11);
            data.grayValues[i] = val;
        }
    }

    float maxGrad = 0.0f;
    int maxGradIdx = -1;
    for (int i = 1; i < numSamples - 1; ++i)
    {
        float grad = std::abs(data.grayValues[i + 1] - data.grayValues[i - 1]) / 2.0f;
        data.gradientValues[i] = grad;
        if (grad > maxGrad)
        {
            maxGrad = grad;
            maxGradIdx = i;
        }
    }

    data.maxGradientValue = maxGrad;
    data.maxGradientIndex = maxGradIdx;
    if (maxGradIdx >= 0)
    {
        double t = static_cast<double>(maxGradIdx) / (numSamples - 1);
        data.maxGradientPoint = QPointF(_profileStartPt.x() + t * dx, _profileStartPt.y() + t * dy);
    }

    emit LineProfileUpdated(data);
}

void ImageViewer::HandleMouseMove(QGraphicsView* view, const QPointF& scenePos)
{
    if (!view) return;

    int x = static_cast<int>(scenePos.x());
    int y = static_cast<int>(scenePos.y());

    if (view == ui->viewSource)
    {
        if (!_currentOriginalMat.empty() && x >= 0 && x < _currentOriginalMat.cols && y >= 0 && y < _currentOriginalMat.rows)
        {
            PixelProbeInfo probe = MatUtils::GetPixelInfo(_currentOriginalMat, x, y);
            ui->lblPixelProbe->setText(QString("[原图] %1").arg(QString::fromStdString(probe.FormattedText)));
        }
        else
        {
            ui->lblPixelProbe->setText("[原图] 超出图像边界");
        }
    }
    else
    {
        if (!_currentProcessedMat.empty() && x >= 0 && x < _currentProcessedMat.cols && y >= 0 && y < _currentProcessedMat.rows)
        {
            PixelProbeInfo probe = MatUtils::GetPixelInfo(_currentProcessedMat, x, y);
            emit PixelHovered(probe);
            QString prefix = (_compareMode == ViewCompareMode::SideBySide || _compareMode == ViewCompareMode::TopBottom)
                                 ? "[处理图] "
                                 : "";
            ui->lblPixelProbe->setText(prefix + QString::fromStdString(probe.FormattedText));
        }
        else
        {
            ui->lblPixelProbe->setText("超出图像边界");
        }
    }
}

namespace
{
constexpr double kRoiPi = 3.14159265358979323846;

double DegToRadRoi(double deg)
{
    return deg * kRoiPi / 180.0;
}

double NormalizeAngleDegRoi(double deg)
{
    double a = std::fmod(deg, 360.0);
    if (a > 180.0)
    {
        a -= 360.0;
    }
    else if (a <= -180.0)
    {
        a += 360.0;
    }
    return a;
}

QPointF LocalToSceneOffset(double lx, double ly, double angleDeg)
{
    if (std::abs(angleDeg) < 1e-6)
    {
        return QPointF(lx, ly);
    }
    const double rad = DegToRadRoi(angleDeg);
    const double c = std::cos(rad);
    const double s = std::sin(rad);
    return QPointF(lx * c - ly * s, lx * s + ly * c);
}

double PointToSegmentDistance(const QPointF& p, const QPointF& a, const QPointF& b)
{
    const double dx = b.x() - a.x();
    const double dy = b.y() - a.y();
    const double lenSq = dx * dx + dy * dy;
    if (lenSq < 1e-9)
    {
        return QLineF(p, a).length();
    }
    const double t = std::clamp(((p.x() - a.x()) * dx + (p.y() - a.y()) * dy) / lenSq, 0.0, 1.0);
    const QPointF proj(a.x() + t * dx, a.y() + t * dy);
    return QLineF(p, proj).length();
}

QColor GetRoiRoleQColor(RoiRole role)
{
    switch (role)
    {
        case RoiRole::Locating:
            return QColor(0, 190, 255);
        case RoiRole::Inspection:
            return QColor(0, 220, 90);
        case RoiRole::ExcludeMask:
            return QColor(240, 70, 60);
        case RoiRole::Measurement:
            return QColor(255, 215, 0);
        default:
            return QColor(200, 200, 200);
    }
}
} // namespace

void ImageViewer::ClearRoiGraphicsItems()
{
    for (QGraphicsItem* item : _roiGraphicsItems)
    {
        if (item)
        {
            _scene->removeItem(item);
            delete item;
        }
    }
    _roiGraphicsItems.clear();
}

void ImageViewer::SetRoisOverlay(
    const std::vector<RoiRegion>& rois,
    const FixturePose* fixture,
    bool editable)
{
    _roiOverlayList = rois;
    _roiEditable = editable;
    _roiDragIndex = -1;
    _roiDragMode = RoiDragMode::None;
    _roiDragVertexIndex = -1;
    _roiHoverIndex = -1;
    _roiHoverMode = RoiDragMode::None;
    _roiHoverVertexIndex = -1;

    if (fixture != nullptr)
    {
        _activeFixture = *fixture;
        _hasActiveFixture = true;
    }
    else
    {
        _hasActiveFixture = false;
    }
    RenderRoisOverlay();
}

void ImageViewer::StartRoiDrawing(RoiRole role, RoiShapeType shape)
{
    if (_isLineProfileMode)
    {
        SetLineProfileActive(false);
    }
    _isRoiDrawMode = true;
    _drawRole = role;
    _drawShape = shape;
    _isDraggingNewRoi = false;
    _polygonDraftPts.clear();
    ui->graphicsView->setDragMode(QGraphicsView::NoDrag);
    ui->graphicsView->viewport()->setCursor(Qt::CrossCursor);
}

void ImageViewer::StopRoiDrawing()
{
    _isRoiDrawMode = false;
    _isDraggingNewRoi = false;
    _polygonDraftPts.clear();
    if (_roiDraftItem)
    {
        _roiDraftItem->setVisible(false);
    }
    if (!_isLineProfileMode)
    {
        ui->graphicsView->setDragMode(QGraphicsView::ScrollHandDrag);
        ui->graphicsView->viewport()->setCursor(Qt::ArrowCursor);
    }
}

RoiRegion ImageViewer::GetDisplayRoi(int index) const
{
    const RoiRegion& raw = _roiOverlayList[static_cast<size_t>(index)];
    if (_hasActiveFixture && _activeFixture.Valid)
    {
        return FixtureTransformUtils::TransformRoi(raw, _activeFixture);
    }
    return raw;
}

QPainterPath ImageViewer::BuildRoiPainterPath(const RoiRegion& roi) const
{
    QPainterPath path;
    if (roi.Shape == RoiShapeType::Rectangle)
    {
        path.addRect(roi.Center.x - roi.Width * 0.5, roi.Center.y - roi.Height * 0.5, roi.Width, roi.Height);
    }
    else if (roi.Shape == RoiShapeType::RotatedRect)
    {
        cv::RotatedRect rr(
            cv::Point2f(static_cast<float>(roi.Center.x), static_cast<float>(roi.Center.y)),
            cv::Size2f(static_cast<float>(roi.Width), static_cast<float>(roi.Height)),
            static_cast<float>(roi.AngleDeg));
        cv::Point2f pts[4];
        rr.points(pts);
        QPolygonF poly;
        for (int k = 0; k < 4; ++k)
        {
            poly << QPointF(pts[k].x, pts[k].y);
        }
        path.addPolygon(poly);
        path.closeSubpath();
    }
    else if (roi.Shape == RoiShapeType::Circle)
    {
        path.addEllipse(QPointF(roi.Center.x, roi.Center.y), roi.OuterRadius, roi.OuterRadius);
    }
    else if (roi.Shape == RoiShapeType::Ring)
    {
        path.addEllipse(QPointF(roi.Center.x, roi.Center.y), roi.OuterRadius, roi.OuterRadius);
        if (roi.InnerRadius > 1.0)
        {
            path.addEllipse(QPointF(roi.Center.x, roi.Center.y), roi.InnerRadius, roi.InnerRadius);
        }
    }
    else if (roi.Shape == RoiShapeType::Polygon && !roi.PolygonPoints.empty())
    {
        QPolygonF poly;
        for (const auto& pt : roi.PolygonPoints)
        {
            poly << QPointF(pt.x, pt.y);
        }
        path.addPolygon(poly);
        path.closeSubpath();
    }
    return path;
}

std::vector<ImageViewer::RoiHandleInfo> ImageViewer::ComputeRoiHandles(const RoiRegion& dispRoi) const
{
    std::vector<RoiHandleInfo> handles;
    const double viewScale = std::max(0.05, ui->graphicsView->transform().m11());

    if (dispRoi.Shape == RoiShapeType::Rectangle || dispRoi.Shape == RoiShapeType::RotatedRect)
    {
        const double hw = dispRoi.Width * 0.5;
        const double hh = dispRoi.Height * 0.5;
        const double ang = (dispRoi.Shape == RoiShapeType::RotatedRect) ? dispRoi.AngleDeg : 0.0;
        const QPointF c(dispRoi.Center.x, dispRoi.Center.y);

        const struct
        {
            RoiDragMode Mode;
            double Lx;
            double Ly;
        } specs[] = {
            { RoiDragMode::ResizeNW, -hw, -hh },
            { RoiDragMode::ResizeN, 0.0, -hh },
            { RoiDragMode::ResizeNE, hw, -hh },
            { RoiDragMode::ResizeE, hw, 0.0 },
            { RoiDragMode::ResizeSE, hw, hh },
            { RoiDragMode::ResizeS, 0.0, hh },
            { RoiDragMode::ResizeSW, -hw, hh },
            { RoiDragMode::ResizeW, -hw, 0.0 }
        };

        for (const auto& sp : specs)
        {
            handles.push_back({ sp.Mode, c + LocalToSceneOffset(sp.Lx, sp.Ly, ang), -1 });
        }

        if (dispRoi.Shape == RoiShapeType::RotatedRect)
        {
            const double armOffset = hh + 24.0 / viewScale;
            handles.push_back({ RoiDragMode::RotateHandle, c + LocalToSceneOffset(0.0, -armOffset, ang), -1 });
        }
    }
    else if (dispRoi.Shape == RoiShapeType::Circle || dispRoi.Shape == RoiShapeType::Ring)
    {
        const QPointF c(dispRoi.Center.x, dispRoi.Center.y);
        const double rOut = dispRoi.OuterRadius;
        handles.push_back({ RoiDragMode::CircleRadius, QPointF(c.x() + rOut, c.y()), -1 });
        handles.push_back({ RoiDragMode::CircleRadius, QPointF(c.x(), c.y() + rOut), -1 });
        handles.push_back({ RoiDragMode::CircleRadius, QPointF(c.x() - rOut, c.y()), -1 });
        handles.push_back({ RoiDragMode::CircleRadius, QPointF(c.x(), c.y() - rOut), -1 });

        if (dispRoi.Shape == RoiShapeType::Ring)
        {
            const double rIn = dispRoi.InnerRadius;
            const double diag = rIn * 0.70710678;
            handles.push_back({ RoiDragMode::RingInnerRadius, QPointF(c.x() + diag, c.y() + diag), -1 });
            handles.push_back({ RoiDragMode::RingInnerRadius, QPointF(c.x() - diag, c.y() - diag), -1 });
        }
    }
    else if (dispRoi.Shape == RoiShapeType::Polygon)
    {
        for (size_t v = 0; v < dispRoi.PolygonPoints.size(); ++v)
        {
            handles.push_back({
                RoiDragMode::PolygonVertex,
                QPointF(dispRoi.PolygonPoints[v].x, dispRoi.PolygonPoints[v].y),
                static_cast<int>(v)
            });
        }
    }

    return handles;
}

bool ImageViewer::HitTestRoiInteraction(
    const QPointF& scenePos,
    int& outIndex,
    RoiDragMode& outMode,
    int& outVertexIdx) const
{
    const double viewScale = std::max(0.05, ui->graphicsView->transform().m11());
    const double handleTol = 11.0 / viewScale;
    const double edgeTol = 7.0 / viewScale;

    // 第一轮优先匹配各 ROI 的尺寸/旋转/顶点控制手柄
    double bestHandleDist = handleTol;
    bool foundHandle = false;
    for (int i = static_cast<int>(_roiOverlayList.size()) - 1; i >= 0; --i)
    {
        if (!_roiOverlayList[static_cast<size_t>(i)].Enabled)
        {
            continue;
        }
        const RoiRegion dispRoi = GetDisplayRoi(i);
        const auto handles = ComputeRoiHandles(dispRoi);
        for (const auto& h : handles)
        {
            const double d = QLineF(scenePos, h.ScenePos).length();
            if (d <= bestHandleDist)
            {
                bestHandleDist = d;
                outIndex = i;
                outMode = h.Mode;
                outVertexIdx = h.VertexIndex;
                foundHandle = true;
            }
        }
    }
    if (foundHandle)
    {
        return true;
    }

    // 第二轮匹配中心十字点、边框线或内部区域（整体移动位置）
    for (int i = static_cast<int>(_roiOverlayList.size()) - 1; i >= 0; --i)
    {
        if (!_roiOverlayList[static_cast<size_t>(i)].Enabled)
        {
            continue;
        }
        const RoiRegion dispRoi = GetDisplayRoi(i);
        const QPointF centerPt(dispRoi.Center.x, dispRoi.Center.y);
        if (QLineF(scenePos, centerPt).length() <= handleTol)
        {
            outIndex = i;
            outMode = RoiDragMode::MoveBody;
            outVertexIdx = -1;
            return true;
        }

        const QPainterPath path = BuildRoiPainterPath(dispRoi);
        if (path.contains(scenePos))
        {
            outIndex = i;
            outMode = RoiDragMode::MoveBody;
            outVertexIdx = -1;
            return true;
        }

        bool nearBorder = false;
        if (dispRoi.Shape == RoiShapeType::Circle || dispRoi.Shape == RoiShapeType::Ring)
        {
            const double distC = QLineF(scenePos, centerPt).length();
            if (std::abs(distC - dispRoi.OuterRadius) <= edgeTol)
            {
                nearBorder = true;
            }
            else if (dispRoi.Shape == RoiShapeType::Ring && std::abs(distC - dispRoi.InnerRadius) <= edgeTol)
            {
                nearBorder = true;
            }
        }
        else if (dispRoi.Shape == RoiShapeType::Rectangle || dispRoi.Shape == RoiShapeType::RotatedRect)
        {
            const double hw = dispRoi.Width * 0.5;
            const double hh = dispRoi.Height * 0.5;
            const double ang = (dispRoi.Shape == RoiShapeType::RotatedRect) ? dispRoi.AngleDeg : 0.0;
            const QPointF corners[4] = {
                centerPt + LocalToSceneOffset(-hw, -hh, ang),
                centerPt + LocalToSceneOffset(hw, -hh, ang),
                centerPt + LocalToSceneOffset(hw, hh, ang),
                centerPt + LocalToSceneOffset(-hw, hh, ang)
            };
            for (int k = 0; k < 4; ++k)
            {
                if (PointToSegmentDistance(scenePos, corners[k], corners[(k + 1) % 4]) <= edgeTol)
                {
                    nearBorder = true;
                    break;
                }
            }
        }
        else if (dispRoi.Shape == RoiShapeType::Polygon && dispRoi.PolygonPoints.size() >= 2)
        {
            const size_t n = dispRoi.PolygonPoints.size();
            for (size_t k = 0; k < n; ++k)
            {
                const QPointF a(dispRoi.PolygonPoints[k].x, dispRoi.PolygonPoints[k].y);
                const QPointF b(dispRoi.PolygonPoints[(k + 1) % n].x, dispRoi.PolygonPoints[(k + 1) % n].y);
                if (PointToSegmentDistance(scenePos, a, b) <= edgeTol)
                {
                    nearBorder = true;
                    break;
                }
            }
        }

        if (nearBorder)
        {
            outIndex = i;
            outMode = RoiDragMode::MoveBody;
            outVertexIdx = -1;
            return true;
        }
    }

    return false;
}

Qt::CursorShape ImageViewer::GetCursorForRoiDragMode(const RoiRegion& dispRoi, RoiDragMode mode) const
{
    if (mode == RoiDragMode::MoveBody)
    {
        return Qt::SizeAllCursor;
    }
    if (mode == RoiDragMode::RotateHandle)
    {
        return Qt::PointingHandCursor;
    }
    if (mode == RoiDragMode::CircleRadius || mode == RoiDragMode::RingInnerRadius || mode == RoiDragMode::PolygonVertex)
    {
        return Qt::CrossCursor;
    }

    double baseDeg = 0.0;
    switch (mode)
    {
        case RoiDragMode::ResizeE:
        case RoiDragMode::ResizeW:
            baseDeg = 0.0;
            break;
        case RoiDragMode::ResizeSE:
        case RoiDragMode::ResizeNW:
            baseDeg = 45.0;
            break;
        case RoiDragMode::ResizeS:
        case RoiDragMode::ResizeN:
            baseDeg = 90.0;
            break;
        case RoiDragMode::ResizeSW:
        case RoiDragMode::ResizeNE:
            baseDeg = 135.0;
            break;
        default:
            return Qt::ArrowCursor;
    }

    const double totalDeg = (dispRoi.Shape == RoiShapeType::RotatedRect)
                                ? (baseDeg + dispRoi.AngleDeg)
                                : baseDeg;
    double modDeg = std::fmod(totalDeg, 180.0);
    if (modDeg < 0.0)
    {
        modDeg += 180.0;
    }

    if (modDeg < 22.5 || modDeg >= 157.5)
    {
        return Qt::SizeHorCursor;
    }
    if (modDeg < 67.5)
    {
        return Qt::SizeFDiagCursor;
    }
    if (modDeg < 112.5)
    {
        return Qt::SizeVerCursor;
    }
    return Qt::SizeBDiagCursor;
}

void ImageViewer::ApplyRoiDragAtScenePos(const QPointF& scenePos)
{
    if (_roiDragIndex < 0 || _roiDragIndex >= static_cast<int>(_roiOverlayList.size()))
    {
        return;
    }

    RoiRegion disp = _roiDragStartDisp;
    const QPointF totalDelta = scenePos - _roiDragStartPt;

    if (_roiDragMode == RoiDragMode::MoveBody)
    {
        disp.Center.x = _roiDragStartDisp.Center.x + totalDelta.x();
        disp.Center.y = _roiDragStartDisp.Center.y + totalDelta.y();
        for (size_t i = 0; i < disp.PolygonPoints.size(); ++i)
        {
            disp.PolygonPoints[i].x = _roiDragStartDisp.PolygonPoints[i].x + totalDelta.x();
            disp.PolygonPoints[i].y = _roiDragStartDisp.PolygonPoints[i].y + totalDelta.y();
        }
    }
    else if (_roiDragMode == RoiDragMode::RotateHandle && disp.Shape == RoiShapeType::RotatedRect)
    {
        const double startAng = std::atan2(_roiDragStartPt.y() - _roiDragStartDisp.Center.y,
                                           _roiDragStartPt.x() - _roiDragStartDisp.Center.x) * 180.0 / kRoiPi;
        const double curAng = std::atan2(scenePos.y() - _roiDragStartDisp.Center.y,
                                         scenePos.x() - _roiDragStartDisp.Center.x) * 180.0 / kRoiPi;
        disp.AngleDeg = NormalizeAngleDegRoi(_roiDragStartDisp.AngleDeg + (curAng - startAng));
    }
    else if (_roiDragMode == RoiDragMode::CircleRadius &&
             (disp.Shape == RoiShapeType::Circle || disp.Shape == RoiShapeType::Ring))
    {
        const double dist = std::hypot(scenePos.x() - _roiDragStartDisp.Center.x,
                                       scenePos.y() - _roiDragStartDisp.Center.y);
        disp.OuterRadius = std::max(6.0, dist);
        if (disp.Shape == RoiShapeType::Ring && disp.InnerRadius >= disp.OuterRadius - 2.0)
        {
            disp.InnerRadius = std::max(0.0, disp.OuterRadius - 2.0);
        }
    }
    else if (_roiDragMode == RoiDragMode::RingInnerRadius && disp.Shape == RoiShapeType::Ring)
    {
        const double dist = std::hypot(scenePos.x() - _roiDragStartDisp.Center.x,
                                       scenePos.y() - _roiDragStartDisp.Center.y);
        disp.InnerRadius = std::clamp(dist, 2.0, std::max(2.0, _roiDragStartDisp.OuterRadius - 2.0));
    }
    else if (_roiDragMode == RoiDragMode::PolygonVertex && disp.Shape == RoiShapeType::Polygon)
    {
        if (_roiDragVertexIndex >= 0 &&
            _roiDragVertexIndex < static_cast<int>(disp.PolygonPoints.size()))
        {
            disp.PolygonPoints[static_cast<size_t>(_roiDragVertexIndex)] = cv::Point2d(scenePos.x(), scenePos.y());
            double sx = 0.0;
            double sy = 0.0;
            for (const auto& pt : disp.PolygonPoints)
            {
                sx += pt.x;
                sy += pt.y;
            }
            if (!disp.PolygonPoints.empty())
            {
                disp.Center = cv::Point2d(sx / disp.PolygonPoints.size(), sy / disp.PolygonPoints.size());
            }
        }
    }
    else if (disp.Shape == RoiShapeType::Rectangle || disp.Shape == RoiShapeType::RotatedRect)
    {
        const double ang = (disp.Shape == RoiShapeType::RotatedRect) ? _roiDragStartDisp.AngleDeg : 0.0;
        const double rad = DegToRadRoi(ang);
        const double c = std::cos(rad);
        const double s = std::sin(rad);

        // 将鼠标位移投影到矩形自身局部轴，固定对侧锚点实现无漂移精准缩放
        const double dxLocal = totalDelta.x() * c + totalDelta.y() * s;
        const double dyLocal = -totalDelta.x() * s + totalDelta.y() * c;

        double left = -_roiDragStartDisp.Width * 0.5;
        double right = _roiDragStartDisp.Width * 0.5;
        double top = -_roiDragStartDisp.Height * 0.5;
        double bottom = _roiDragStartDisp.Height * 0.5;

        const bool moveW = (_roiDragMode == RoiDragMode::ResizeNW ||
                            _roiDragMode == RoiDragMode::ResizeW ||
                            _roiDragMode == RoiDragMode::ResizeSW);
        const bool moveE = (_roiDragMode == RoiDragMode::ResizeNE ||
                            _roiDragMode == RoiDragMode::ResizeE ||
                            _roiDragMode == RoiDragMode::ResizeSE);
        const bool moveN = (_roiDragMode == RoiDragMode::ResizeNW ||
                            _roiDragMode == RoiDragMode::ResizeN ||
                            _roiDragMode == RoiDragMode::ResizeNE);
        const bool moveS = (_roiDragMode == RoiDragMode::ResizeSW ||
                            _roiDragMode == RoiDragMode::ResizeS ||
                            _roiDragMode == RoiDragMode::ResizeSE);

        if (moveW) left += dxLocal;
        if (moveE) right += dxLocal;
        if (moveN) top += dyLocal;
        if (moveS) bottom += dyLocal;

        constexpr double kMinExtent = 8.0;
        if (moveW && right - left < kMinExtent) left = right - kMinExtent;
        if (moveE && right - left < kMinExtent) right = left + kMinExtent;
        if (moveN && bottom - top < kMinExtent) top = bottom - kMinExtent;
        if (moveS && bottom - top < kMinExtent) bottom = top + kMinExtent;

        const double cxLocal = (left + right) * 0.5;
        const double cyLocal = (top + bottom) * 0.5;
        disp.Center.x = _roiDragStartDisp.Center.x + (cxLocal * c - cyLocal * s);
        disp.Center.y = _roiDragStartDisp.Center.y + (cxLocal * s + cyLocal * c);
        disp.Width = right - left;
        disp.Height = bottom - top;
    }

    RoiRegion& target = _roiOverlayList[static_cast<size_t>(_roiDragIndex)];
    if (_hasActiveFixture && _activeFixture.Valid && target.BindToFixture)
    {
        target = FixtureTransformUtils::InverseTransformRoi(disp, _activeFixture, _roiDragOriginalShape);
    }
    else
    {
        target = disp;
    }

    RenderRoisOverlay();

    if (disp.Shape == RoiShapeType::Circle || disp.Shape == RoiShapeType::Ring)
    {
        ui->lblPixelProbe->setText(
            QString("调整 ROI: 圆心(%1, %2) 外半径=%3%4")
                .arg(static_cast<int>(std::round(disp.Center.x)))
                .arg(static_cast<int>(std::round(disp.Center.y)))
                .arg(static_cast<int>(std::round(disp.OuterRadius)))
                .arg(disp.Shape == RoiShapeType::Ring
                         ? QString(" 内半径=%1").arg(static_cast<int>(std::round(disp.InnerRadius)))
                         : QString("")));
    }
    else if (disp.Shape == RoiShapeType::Polygon)
    {
        ui->lblPixelProbe->setText(
            QString("调整 ROI: 多边形 中心(%1, %2) 顶点数=%3")
                .arg(static_cast<int>(std::round(disp.Center.x)))
                .arg(static_cast<int>(std::round(disp.Center.y)))
                .arg(disp.PolygonPoints.size()));
    }
    else
    {
        ui->lblPixelProbe->setText(
            QString("调整 ROI: 中心(%1, %2) 尺寸=%3×%4%5")
                .arg(static_cast<int>(std::round(disp.Center.x)))
                .arg(static_cast<int>(std::round(disp.Center.y)))
                .arg(static_cast<int>(std::round(disp.Width)))
                .arg(static_cast<int>(std::round(disp.Height)))
                .arg(disp.Shape == RoiShapeType::RotatedRect
                         ? QString(" 角度=%1°").arg(QString::number(disp.AngleDeg, 'f', 1))
                         : QString("")));
    }
}

void ImageViewer::UpdateRoiHoverState(const QPointF& scenePos)
{
    int hoverIdx = -1;
    RoiDragMode hoverMode = RoiDragMode::None;
    int hoverVert = -1;
    const bool hit = HitTestRoiInteraction(scenePos, hoverIdx, hoverMode, hoverVert);

    if (hit)
    {
        const RoiRegion dispRoi = GetDisplayRoi(hoverIdx);
        ui->graphicsView->viewport()->setCursor(GetCursorForRoiDragMode(dispRoi, hoverMode));
    }
    else
    {
        ui->graphicsView->viewport()->unsetCursor();
    }

    if (hoverIdx != _roiHoverIndex || hoverMode != _roiHoverMode || hoverVert != _roiHoverVertexIndex)
    {
        _roiHoverIndex = hoverIdx;
        _roiHoverMode = hoverMode;
        _roiHoverVertexIndex = hoverVert;
        RenderRoisOverlay();
    }
}

void ImageViewer::RenderRoisOverlay()
{
    ClearRoiGraphicsItems();

    const double viewScale = std::max(0.05, ui->graphicsView->transform().m11());

    for (size_t i = 0; i < _roiOverlayList.size(); ++i)
    {
        const int idx = static_cast<int>(i);
        const RoiRegion roi = GetDisplayRoi(idx);
        QColor color = GetRoiRoleQColor(roi.Role);
        if (!roi.Enabled)
        {
            color.setAlpha(90);
        }

        const bool isFocused = (_roiDragIndex == idx || _roiHoverIndex == idx);
        const QPainterPath path = BuildRoiPainterPath(roi);

        auto* shapeItem = new QGraphicsPathItem(path);
        QPen pen(color, isFocused ? 2.8 : 2.0, roi.Role == RoiRole::ExcludeMask ? Qt::DashLine : Qt::SolidLine);
        shapeItem->setPen(pen);
        QColor fill = color;
        fill.setAlpha(roi.Role == RoiRole::ExcludeMask ? (isFocused ? 60 : 40) : (isFocused ? 38 : 20));
        shapeItem->setBrush(QBrush(fill));
        shapeItem->setAcceptedMouseButtons(Qt::NoButton);
        shapeItem->setZValue(90);
        _scene->addItem(shapeItem);
        _roiGraphicsItems.push_back(shapeItem);

        // 构造防重复且包含尺寸简注的清晰标题文字
        const QString roleName = QString::fromStdString(RoiRoleToDisplayName(roi.Role));
        const QString rawName = QString::fromStdString(roi.Name).trimmed();
        QString baseTitle;
        if (rawName.isEmpty() || rawName == roleName)
        {
            baseTitle = roleName;
        }
        else if (rawName.startsWith(roleName))
        {
            baseTitle = rawName;
        }
        else
        {
            baseTitle = QString("[%1] %2").arg(roleName, rawName);
        }

        QString dimSuffix;
        if (roi.Shape == RoiShapeType::Circle)
        {
            dimSuffix = QString(" R=%1").arg(static_cast<int>(std::round(roi.OuterRadius)));
        }
        else if (roi.Shape == RoiShapeType::Ring)
        {
            dimSuffix = QString(" R=%1/%2")
                            .arg(static_cast<int>(std::round(roi.InnerRadius)))
                            .arg(static_cast<int>(std::round(roi.OuterRadius)));
        }
        else if (roi.Shape == RoiShapeType::Rectangle || roi.Shape == RoiShapeType::RotatedRect)
        {
            dimSuffix = QString(" %1×%2")
                            .arg(static_cast<int>(std::round(roi.Width)))
                            .arg(static_cast<int>(std::round(roi.Height)));
        }
        const QString titleText = baseTitle + dimSuffix;

        // 屏幕固定像素大小的深色圆角徽章标签，完全遮挡底层纹理并杜绝叠字
        auto* badgeItem = new QGraphicsPathItem();
        badgeItem->setFlag(QGraphicsItem::ItemIgnoresTransformations, true);
        badgeItem->setAcceptedMouseButtons(Qt::NoButton);
        badgeItem->setZValue(92);

        auto* labelItem = new QGraphicsTextItem(titleText, badgeItem);
        labelItem->setDefaultTextColor(Qt::white);
        labelItem->setFont(QFont("Microsoft YaHei UI", 8, QFont::Bold));
        labelItem->setAcceptedMouseButtons(Qt::NoButton);

        const QRectF textRect = labelItem->boundingRect();
        const double padX = 5.0;
        const double padY = 1.0;
        const double badgeW = textRect.width() + padX * 2.0 + 3.0;
        const double badgeH = textRect.height() + padY * 2.0;

        const QRectF br = path.boundingRect();
        const bool placeOutsideTop = (br.top() * viewScale >= badgeH + 6.0);
        const QRectF bgRect(
            placeOutsideTop ? 0.0 : 4.0,
            placeOutsideTop ? (-badgeH - 4.0) : 4.0,
            badgeW,
            badgeH);

        QPainterPath bgPath;
        bgPath.addRoundedRect(bgRect, 3.0, 3.0);
        badgeItem->setPath(bgPath);
        badgeItem->setPen(QPen(color, isFocused ? 1.6 : 1.1));
        badgeItem->setBrush(QBrush(QColor(16, 20, 26, 225)));
        badgeItem->setPos(br.left(), br.top());

        auto* accentBar = new QGraphicsRectItem(bgRect.left() + 1.5, bgRect.top() + 2.5, 3.0, badgeH - 5.0, badgeItem);
        accentBar->setPen(Qt::NoPen);
        accentBar->setBrush(QBrush(color));
        accentBar->setAcceptedMouseButtons(Qt::NoButton);

        labelItem->setPos(bgRect.left() + padX + 1.0, bgRect.top() + padY - 1.0);
        _scene->addItem(badgeItem);
        _roiGraphicsItems.push_back(badgeItem);

        if (_roiEditable && roi.Enabled)
        {
            // 1. 中心位置移动手柄（恒定屏幕大小，带十字标记）
            const bool isCenterActive = (isFocused && (_roiDragMode == RoiDragMode::MoveBody || _roiHoverMode == RoiDragMode::MoveBody));
            const double cr = isCenterActive ? 6.0 : 4.5;
            auto* centerHandle = new QGraphicsEllipseItem(-cr, -cr, cr * 2.0, cr * 2.0);
            centerHandle->setFlag(QGraphicsItem::ItemIgnoresTransformations, true);
            centerHandle->setPos(roi.Center.x, roi.Center.y);
            centerHandle->setPen(QPen(Qt::white, 1.5));
            centerHandle->setBrush(QBrush(isCenterActive ? QColor(255, 225, 70) : color));
            centerHandle->setAcceptedMouseButtons(Qt::NoButton);
            centerHandle->setZValue(95);
            _scene->addItem(centerHandle);
            _roiGraphicsItems.push_back(centerHandle);

            // 2. 旋转矩形旋转连接虚线
            const auto handles = ComputeRoiHandles(roi);
            if (roi.Shape == RoiShapeType::RotatedRect)
            {
                const QPointF topMid = QPointF(roi.Center.x, roi.Center.y) + LocalToSceneOffset(0.0, -roi.Height * 0.5, roi.AngleDeg);
                for (const auto& h : handles)
                {
                    if (h.Mode == RoiDragMode::RotateHandle)
                    {
                        auto* rotLine = new QGraphicsPathItem();
                        QPainterPath lp;
                        lp.moveTo(topMid);
                        lp.lineTo(h.ScenePos);
                        rotLine->setPath(lp);
                        rotLine->setPen(QPen(QColor(180, 140, 255), 1.5, Qt::DashLine));
                        rotLine->setAcceptedMouseButtons(Qt::NoButton);
                        rotLine->setZValue(94);
                        _scene->addItem(rotLine);
                        _roiGraphicsItems.push_back(rotLine);
                        break;
                    }
                }
            }

            // 3. 8向角边/半径/顶点/旋转控制手柄（均保持屏幕像素大小清晰可点）
            for (const auto& h : handles)
            {
                const bool isHdlActive = isFocused &&
                                         ((_roiDragIndex == idx && _roiDragMode == h.Mode && _roiDragVertexIndex == h.VertexIndex) ||
                                          (_roiHoverIndex == idx && _roiHoverMode == h.Mode && _roiHoverVertexIndex == h.VertexIndex));
                const double hr = isHdlActive ? 6.0 : 4.5;

                QAbstractGraphicsShapeItem* hdlItem = nullptr;
                if (h.Mode == RoiDragMode::RotateHandle || h.Mode == RoiDragMode::CircleRadius || h.Mode == RoiDragMode::RingInnerRadius)
                {
                    hdlItem = new QGraphicsEllipseItem(-hr, -hr, hr * 2.0, hr * 2.0);
                }
                else
                {
                    hdlItem = new QGraphicsRectItem(-hr, -hr, hr * 2.0, hr * 2.0);
                }

                hdlItem->setFlag(QGraphicsItem::ItemIgnoresTransformations, true);
                hdlItem->setPos(h.ScenePos);
                if (h.Mode == RoiDragMode::RotateHandle)
                {
                    hdlItem->setPen(QPen(Qt::white, 1.5));
                    hdlItem->setBrush(QBrush(isHdlActive ? QColor(255, 225, 70) : QColor(170, 110, 255)));
                }
                else if (h.Mode == RoiDragMode::RingInnerRadius)
                {
                    hdlItem->setPen(QPen(Qt::black, 1.4));
                    hdlItem->setBrush(QBrush(isHdlActive ? QColor(255, 225, 70) : QColor(0, 240, 220)));
                }
                else
                {
                    hdlItem->setPen(QPen(color, 1.8));
                    hdlItem->setBrush(QBrush(isHdlActive ? QColor(255, 225, 70) : Qt::white));
                }
                hdlItem->setAcceptedMouseButtons(Qt::NoButton);
                hdlItem->setZValue(96);
                _scene->addItem(hdlItem);
                _roiGraphicsItems.push_back(hdlItem);
            }
        }
    }
}

void ImageViewer::UpdateRoiDraftVisual()
{
    if (!_roiDraftItem)
    {
        return;
    }

    QColor c = GetRoiRoleQColor(_drawRole);
    _roiDraftItem->setPen(QPen(c, 2.0, Qt::DashLine));
    QPainterPath path;

    if (_drawShape == RoiShapeType::Polygon)
    {
        if (!_polygonDraftPts.empty())
        {
            path.moveTo(_polygonDraftPts[0].x, _polygonDraftPts[0].y);
            for (size_t i = 1; i < _polygonDraftPts.size(); ++i)
            {
                path.lineTo(_polygonDraftPts[i].x, _polygonDraftPts[i].y);
            }
            path.lineTo(_roiCurrentPt);
        }
    }
    else if (_drawShape == RoiShapeType::Circle || _drawShape == RoiShapeType::Ring)
    {
        double r = QLineF(_roiStartPt, _roiCurrentPt).length();
        path.addEllipse(_roiStartPt, r, r);
        if (_drawShape == RoiShapeType::Ring)
        {
            path.addEllipse(_roiStartPt, r * 0.45, r * 0.45);
        }
    }
    else
    {
        QRectF rect = QRectF(_roiStartPt, _roiCurrentPt).normalized();
        path.addRect(rect);
    }

    _roiDraftItem->setPath(path);
    _roiDraftItem->setVisible(true);
}

RoiRegion ImageViewer::BuildDrawnRoi() const
{
    RoiRegion roi;
    roi.Role = _drawRole;
    roi.Shape = _drawShape;
    roi.Enabled = true;
    roi.BindToFixture = (_drawRole != RoiRole::Locating);
    roi.Name = RoiRoleToDisplayName(_drawRole);

    if (_drawShape == RoiShapeType::Polygon && _polygonDraftPts.size() >= 3)
    {
        roi.PolygonPoints = _polygonDraftPts;
        double sx = 0.0;
        double sy = 0.0;
        for (const auto& pt : _polygonDraftPts)
        {
            sx += pt.x;
            sy += pt.y;
        }
        roi.Center = cv::Point2d(sx / _polygonDraftPts.size(), sy / _polygonDraftPts.size());
    }
    else if (_drawShape == RoiShapeType::Circle || _drawShape == RoiShapeType::Ring)
    {
        double r = std::max(6.0, QLineF(_roiStartPt, _roiCurrentPt).length());
        roi.Center = cv::Point2d(_roiStartPt.x(), _roiStartPt.y());
        roi.OuterRadius = r;
        roi.InnerRadius = (_drawShape == RoiShapeType::Ring) ? (r * 0.45) : 0.0;
    }
    else
    {
        QRectF rect = QRectF(_roiStartPt, _roiCurrentPt).normalized();
        roi.Center = cv::Point2d(rect.center().x(), rect.center().y());
        roi.Width = std::max(8.0, rect.width());
        roi.Height = std::max(8.0, rect.height());
    }
    return roi;
}

