# Canlıya alma hazırlığı

Sunucu erişimi ve domain bilgileri henüz verilmedi; aşağıdaki adımlar hazırlanmıştır, uygulanmamıştır.

## Linux uygulama sunucusu

Sunucuda ayrı bir servis kullanıcısı ve Python sanal ortamı oluşturun. `requirements-server.txt` kurun. `SMART_ATTENDANCE_DB`, `SMART_ATTENDANCE_DEVICE_TOKEN`, `SMART_ATTENDANCE_ADMIN_PASSWORD_HASH`, `SMART_ATTENDANCE_SECRET_KEY` ve `SMART_ATTENDANCE_HTTPS=1` değerlerini Git dışındaki, yalnız servis kullanıcısının okuyabildiği bir ortam dosyasında tutun. Veritabanı ve `data/` dizinini bu kullanıcıya ait yapın.

Uygulamayı Flask geliştirme sunucusuyla internete açmayın. Örnek uygulama komutu:

```bash
.venv/bin/gunicorn --workers 2 --bind 127.0.0.1:8000 'src.web.app:create_app()'
```

Servisi `systemd` ile bu komuta bağlayın. `data/attendance.sqlite3` ve edge kuyrukları hiçbir zaman Git deposuna eklenmez. `SMART_ATTENDANCE_HTTPS=1` güvenli oturum çerezlerini açar.

## Domain, HTTPS ve Cloudflare

Cloudflare DNS altında panel için bir alt alan adı oluşturun. [Cloudflare Tunnel yayımlanan uygulama](https://developers.cloudflare.com/cloudflare-one/networks/connectors/cloudflare-tunnel/routing-to-tunnel/protocols/) ile HTTPS istekleri `http://127.0.0.1:8000` yerel servisine yönlendirilebilir; böylece uygulama portunu doğrudan internete açmak gerekmez. Sunucuya ve domaine erişim verildiğinde gerçek kurulum, oturum açma, cihaz API anahtarı ve HTTPS isteği uçtan uca doğrulanmalıdır. Cihazın API adresi `https://` olmalı; ESP32-CAM MJPEG yayını internetten erişilebilir yapılmamalıdır.

## Cloudflare R2 şifreli SQLite yedeği

[Cloudflare R2 rclone kılavuzuna](https://developers.cloudflare.com/r2/examples/rclone/) göre R2 için S3 uyumlu bir `rclone` remote yapılandırın. Ardından [rclone crypt](https://rclone.org/crypt/) remote'unu bu R2 bucket yolunun üzerine kurun. `crypt` istemci tarafında dosya içeriğini ve varsayılan olarak adını şifreler. R2 erişim bilgileri ve crypt parolası yalnız sunucunun yerel `rclone` yapılandırmasında bulunmalıdır; depoya eklenmez.

`scripts/backup_sqlite.py`, [SQLite Online Backup API](https://sqlite.org/backup.html) ile tutarlı anlık görüntü alır, `PRAGMA integrity_check` uygular ve yalnız `type = crypt` olarak yapılandırılmış hedefe yükler:

```bash
.venv/bin/python scripts/backup_sqlite.py data/attendance.sqlite3 r2crypt:attendance-backups
```

Sunucuda zamanlanmış görev, yedekleme sıklığı, saklama süresi, erişim yetkisi ve düzenli geri yükleme denemesi tanımlanmalıdır. Gerçek R2 yükleme veya geri yükleme henüz yapılmadı. Şifreleme anahtarı kaybedilirse yedek geri açılamaz.
