// accounts/MSAClient.h — Microsoft account login (OAuth2 device code flow →
// Xbox Live XBL → XSTS → Minecraft services → profile). Optional; never blocks
// offline use.
#pragma once

#include "Account.h"

#include <QString>

class QJsonObject;

namespace OpenBlock::Accounts {

/// Microsoft authentication client. All HTTP is synchronous through the NetJob
/// cache (long timeouts); the UI wraps calls in tasks.
void setMsaClientId(const QString& id);

class MSAClient {
   public:
    /// Azure AD application (client) id. Registered per deployment — set via
    /// setMsaClientId() from Settings("accounts/msaClientId") at startup.
    static QString clientId();

    // ---- device code flow ----------------------------------------------------
    struct DeviceCodeStart {
        QString deviceCode;
        QString userCode;
        QString verificationUri;
        int expiresIn = 0;
        int interval = 5;
        bool ok = false;
        QString error;
    };
    /// Step 1: request a device code from login.microsoftonline.com/consumers.
    static DeviceCodeStart startDeviceCodeFlow();
    enum class PollResult { Pending, Done, SlowDown, Error };
    /// Step 2 (repeat while Pending): poll for the token.
    static PollResult pollDeviceCode(const QString& deviceCode, QString* accessTokenOut,
                                     QString* refreshTokenOut, QString* errorOut);

    // ---- Xbox / Minecraft chain -----------------------------------------------
    /// Xbox Live user token from an MS access token.
    static QString xblToken(const QString& msAccessToken, QString* errorOut);
    /// XSTS token from an XBL token (returns the uhs too via out-param).
    static QString xstsToken(const QString& xblToken, QString* userHashOut, QString* errorOut);
    /// Minecraft access token from XSTS identity.
    static QString minecraftAccessToken(const QString& xstsToken, const QString& userHash,
                                        QString* errorOut);
    /// Profile (uuid + name) for a Minecraft access token.
    struct McProfile {
        QString uuid;
        QString name;
        bool ok = false;
    };
    static McProfile profile(const QString& mcAccessToken, QString* errorOut);

    /// Refresh an MS access token from a refresh token.
    static bool refresh(const QString& refreshToken, QString* accessTokenOut,
                        QString* newRefreshTokenOut, QString* errorOut);

    /// Full login from a device code completion: returns a Microsoft Account.
    static Account accountFromTokens(const QString& mcAccessToken,
                                     const QString& msRefreshToken);
};

}  // namespace OpenBlock::Accounts
