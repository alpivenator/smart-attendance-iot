# AGENTS.md — Proje Kuralları

Bu dosya, projede çalışan yapay zeka kodlama araçları ve geliştiriciler için temel mimari ve çalışma kurallarını özetler.

## Mimari ve Modül Sınırları

- `src/camera/`: Görüntü yakalama katmanı. Kamera kaynağı soyutlanmalı; geliştirme ve test aşamalarında donanım (ESP32-CAM / Raspberry Pi) olmadan webcam veya test klasöründeki görüntülerle çalışabilmelidir.
- `src/counting/`: Uç cihazda düşük çözünürlükte hareket tabanlı giriş/çıkış sayımı. Geçici takip kimliği öğrenci kimliği olarak kullanılmaz.
- `src/edge/`: Olay kimliği, kalıcı yerel kuyruk, yeniden gönderim ve cihaz simülatörü. Sunucuyla yalnız HTTP API üzerinden konuşur.
- `src/recognition/`: Yüz tespiti, yüz vektörü (embedding) çıkarma ve karşılaştırma mantığı.
- `src/db/`: SQLite veritabanı şeması, bağlantı yönetimi ve veri erişim katmanı.
- `src/web/`: Öğretim elemanı web paneli ve yoklama kayıtlarını alan HTTP uçları.
- `firmware/esp32_cam/`: ESP32-CAM üzerinde özerk klasik görüntü işleme, aday geçiş sayımı, kamera yayını ve HTTP API. `known_good_2026_12_14/` çalışan önceki kaynakların geri dönüş kopyasıdır.

## Donanım Kısıtı

- Birinci aşamada ESP32-CAM, istemci olmadan görüntü işleme ve aday geçiş sayımı yapar. Raspberry Pi Zero 2 W **512 MB RAM**'e sahiptir; sonraki rolü ölçüm ve uygun model deneyleriyle belirlenecektir. Geçici takip ID'si öğrenci kimliği değildir.

## Dil ve Kod Standartları

- **Kod tabanı** (dosya adları, değişkenler, fonksiyon/sınıf adları, teknik yorumlar ve docstring'ler): İngilizce.
- **Proje dokümantasyonu** (`README.md`, `AGENTS.md`, plan ve kullanıcı iletişimi): Türkçe.
- Fonksiyonlar tek sorumlulukla sınırlı tutulur (I/O, yüz tanıma ve veritabanı mantığı ayrılır) ve açık tip ipuçları (type hints) kullanılır; bu sayede donanımsız test ve paralel geliştirme kolaylaşır.

## Veri Gizliliği ve Güvenlik

- Öğrenci fotoğrafları, yüz vektörleri (`data/`), yerel veritabanları (`*.db`, `*.sqlite`, `*.sqlite3`), Wi-Fi SSID/parola bilgileri ve `.env` dosyaları asla Git deposuna eklenmez.

## Git İş Akışı

- `main` dalı doğrudan değiştirilmez; yalnızca test edilmiş `dev` dalı PR ile `main` dalına birleştirilir.
- Tüm geliştirmeler `dev` dalından açılan `feat/...` veya `fix/...` dallarında yapılır ve Pull Request (PR) ile `dev` dalına birleştirilir.
