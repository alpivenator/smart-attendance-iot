# AGENTS.md — Proje Kuralları

Bu dosya, projede çalışan yapay zeka kodlama araçları ve geliştiriciler için temel mimari ve çalışma kurallarını özetler.

## Mimari ve Modül Sınırları

- `src/camera/`: Görüntü yakalama katmanı. Kamera kaynağı soyutlanmalı; geliştirme ve test aşamalarında donanım (ESP32-CAM / Raspberry Pi) olmadan webcam veya test klasöründeki görüntülerle çalışabilmelidir.
- `src/recognition/`: Yüz tespiti, yüz vektörü (embedding) çıkarma ve karşılaştırma mantığı.
- `src/db/`: SQLite veritabanı şeması, bağlantı yönetimi ve veri erişim katmanı.
- `src/web/`: Öğretim elemanı web paneli ve yoklama kayıtlarını alan HTTP uçları.
- `firmware/esp32_cam/`: ESP32-CAM kartı için `CameraWebServer` yapılandırması ve donanım notları.

## Donanım Kısıtı

- Hedef uç cihaz olan **Raspberry Pi Zero 2 W** yalnızca **512 MB RAM**'e sahiptir. Ağır model yüklemeleri veya gereksiz bellek kopyalarından kaçınılmalıdır; gerekirse yakalama/kırpma Pi üzerinde, yüz tanıma ise sunucu/laptop tarafında çalışabilecek şekilde HTTP sınırları temiz tutulmalıdır.

## Dil ve Kod Standartları

- **Kod tabanı** (dosya adları, değişkenler, fonksiyon/sınıf adları, teknik yorumlar ve docstring'ler): İngilizce.
- **Proje dokümantasyonu** (`README.md`, `AGENTS.md`, plan ve kullanıcı iletişimi): Türkçe.
- Küçük, tek sorumluluklu fonksiyonlar ve açık tip ipuçları (type hints) tercih edilir.

## Veri Gizliliği ve Güvenlik

- Öğrenci fotoğrafları, yüz vektörleri (`data/`), yerel veritabanları (`*.db`, `*.sqlite`, `*.sqlite3`), Wi-Fi SSID/parola bilgileri ve `.env` dosyaları asla Git deposuna eklenmez.

## Git İş Akışı

- `main` dalı doğrudan değiştirilmez; yalnızca test edilmiş `dev` dalı PR ile `main` dalına birleştirilir.
- Tüm geliştirmeler `dev` dalından açılan `feat/...` veya `fix/...` dallarında yapılır ve Pull Request (PR) ile `dev` dalına birleştirilir.
