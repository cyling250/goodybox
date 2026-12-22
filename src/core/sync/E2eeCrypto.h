#pragma once

#include "SyncTypes.h"

#include <QByteArray>
#include <QString>
#include <optional>

namespace goodybox {

// ============================================================
// 跨端端到端加密原语（E2EE v1，与 Android 端字节级一致）：
//   * 密钥派生：PBKDF2-HMAC-SHA256，200,000 次迭代，32B（AES-256）
//     Salt = SHA-256("goodybox-e2ee-v1:" + username.trimmed().toLower())
//   * 密文信封："gb1:" + Base64( IV[12] || Ciphertext[N] || Tag[16] )
//     算法：AES-256-GCM，带 AAD（如 "todo:<uuid>"、"relay-req:<id>"、"relay-res:<id>"）
//   * 本机密钥缓存：Win32 DPAPI（CryptProtectData）加密后落 Settings，明文永不落盘。
// ============================================================
namespace e2ee {

inline constexpr int kKeyBytes = 32;
inline constexpr int kIvBytes = 12;
inline constexpr int kTagBytes = 16;
inline constexpr int kPbkdf2Iterations = 200000;

/** 按账号名 + 独立加密口令派生 32 字节主密钥（Windows CNG 与 Android PBKDF2 完全同构） */
QByteArray deriveMasterKey(const QString &username, const QString &passphrase);

/** AES-256-GCM 加密为 "gb1:<base64>" 信封（空 key 或异常返回空串） */
QString encryptEnvelope(const QByteArray &key32, const QByteArray &plaintext,
                        const QByteArray &aad);

/** 解密 "gb1:<base64>" 信封（验签/AAD/密钥任一不符返回 std::nullopt） */
std::optional<QByteArray> decryptEnvelope(const QByteArray &key32, const QString &envelope,
                                          const QByteArray &aad);

/** 判定字符串是否为 E2EE v1 信封 */
inline bool isEncryptedEnvelope(const QString &s)
{
    return s.startsWith(QLatin1String("gb1:"));
}

/** 本机 DPAPI 封装/解封 32 字节密钥（仅当前 Windows 用户可解） */
QString protectKeyDpapi(const QByteArray &key32);
QByteArray unprotectKeyDpapi(const QString &dpapiBase64);

/** 同步条目加解密（AAD = "todo:" + uuid；明文字段置空，服务端仅盲存密文） */
SyncItem encryptSyncItem(const SyncItem &plain, const QByteArray &key32);
SyncItem decryptSyncItem(const SyncItem &wire, const QByteArray &key32, bool *ok = nullptr);

} // namespace e2ee
} // namespace goodybox
