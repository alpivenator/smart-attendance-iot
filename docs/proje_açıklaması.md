# Proje açıklaması

ESP32-CAM sınıf girişinden görüntüyü yerel Wi-Fi üzerinden MJPEG olarak yayınlar. Raspberry Pi Zero 2 W bu akışı alır, düşük çözünürlüklü görüntüde hareket ve çizgi geçişi ile giriş/çıkış sayar. Pi gerçek öğrenci kimliği veya yüz tanıma modeli tutmaz; geçiş olaylarını ve yalnızca gerekli izinli görüntüleri HTTPS ile merkezi sunucuya gönderir.

Merkezi sunucu Python REST API, SQLite, yoklama yönetimi ve web panelini barındırır. Yüz tanıma prototipi yalnızca izinli gönüllülerle burada çalıştırılır. Fiziksel kişi sayısı ile yoklama kayıtları karşılaştırılır; sayı farkı otomatik devamsızlık kararı değildir.

Raspberry Pi için microSD kart henüz yoktur. Pi yazılımı bu aşamada geliştirme bilgisayarında çalıştırılacak; Pi üzerinde test edildiği iddia edilmeyecektir. Canlı sunucu, domain, Cloudflare DNS/proxy ve R2 şifreli yedekleme sonraki aşamalardır. Gerçek biyometrik veri gerekli izinler alınmadan işlenmez veya yüklenmez.
