#include "NodePropertyDialog.h"
#include <algorithm>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>

NodePropertyDialog::NodePropertyDialog(QWidget* parent)
    : QDialog(parent, Qt::Window | Qt::WindowCloseButtonHint | Qt::WindowTitleHint)
{
    setWindowTitle("节点参数与 ROI 编辑");
    resize(420, 680);
    setMinimumWidth(360);
    setMinimumHeight(460);

    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(6, 6, 6, 6);
    mainLayout->setSpacing(6);

    _propertyPanel = new PropertyPanel(this);
    mainLayout->addWidget(_propertyPanel, 1);

    auto* btnLayout = new QHBoxLayout();
    auto* btnRun = new QPushButton("▶ 执行流程图", this);
    btnRun->setStyleSheet("background-color: #2e7d32; color: white; font-weight: bold; padding: 5px 12px;");
    connect(btnRun, &QPushButton::clicked, this, &NodePropertyDialog::RunFlowRequested);

    auto* btnClose = new QPushButton("关闭", this);
    connect(btnClose, &QPushButton::clicked, this, &QDialog::hide);

    btnLayout->addWidget(btnRun);
    btnLayout->addStretch(1);
    btnLayout->addWidget(btnClose);
    mainLayout->addLayout(btnLayout);
}

void NodePropertyDialog::OpenForNode(const QString& nodeId, const QString& nodeDisplayTitle)
{
    if (!_propertyPanel)
    {
        return;
    }

    if (!isVisible())
    {
        _propertyPanel->SetPrincipleDocVisible(false);
    }

    _propertyPanel->SetCurrentNode(nodeId);
    if (!nodeDisplayTitle.isEmpty())
    {
        setWindowTitle("⚙️ 参数与 ROI 编辑 - " + nodeDisplayTitle);
    }
    else
    {
        setWindowTitle("⚙️ 节点参数与 ROI 编辑");
    }

    if (!_hasPositioned)
    {
        QWidget* anchor = (_anchorRegionWidget && _anchorRegionWidget->isVisible()) ? _anchorRegionWidget : parentWidget();
        if (anchor)
        {
            const QPoint anchorTopLeft = anchor->mapToGlobal(QPoint(0, 0));
            const QSize anchorSize = anchor->size();
            const int targetWidth = std::clamp(anchorSize.width() - 32, 360, 440);
            const int targetHeight = std::min(680, std::max(460, anchorSize.height() - 48));
            resize(targetWidth, targetHeight);

            int posX = anchorTopLeft.x() + std::max(10, (anchorSize.width() - width()) / 2);
            int posY = anchorTopLeft.y() + std::max(36, (anchorSize.height() - height()) / 2);

            if (QScreen* scr = QGuiApplication::screenAt(anchorTopLeft + QPoint(anchorSize.width() / 2, anchorSize.height() / 2)))
            {
                const QRect avail = scr->availableGeometry();
                posX = std::clamp(posX, avail.left() + 8, std::max(avail.left() + 8, avail.right() - width() - 8));
                posY = std::clamp(posY, avail.top() + 8, std::max(avail.top() + 8, avail.bottom() - height() - 8));
            }
            move(posX, posY);
            _hasPositioned = true;
        }
    }

    show();
    raise();
    activateWindow();
}
