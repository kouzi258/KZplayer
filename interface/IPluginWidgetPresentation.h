#ifndef IPLUGINWIDGETPRESENTATION_H
#define IPLUGINWIDGETPRESENTATION_H

#include <QString>
#include <QtPlugin>

class IPluginWidgetPresentation
{
public:
    virtual ~IPluginWidgetPresentation() = default;

    virtual QString widgetIconStem() const = 0;
};

#define IPLUGINWIDGETPRESENTATION_IID \
    "com.qtmusic.IPluginWidgetPresentation/1.0"

Q_DECLARE_INTERFACE(IPluginWidgetPresentation,
                    IPLUGINWIDGETPRESENTATION_IID)

#endif // IPLUGINWIDGETPRESENTATION_H
