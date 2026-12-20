// Why a request didn't work, in words for the user. (Qt's own text for a
// server's error has the whole address in it.)
#pragma once

#include <QNetworkReply>
#include <QNetworkRequest>
#include <QString>

inline QString netProblem(const QNetworkReply *reply)
{
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    return status >= 400 ? QStringLiteral("the server answered with error %1.").arg(status) : reply->errorString() + QLatin1Char('.');
}
