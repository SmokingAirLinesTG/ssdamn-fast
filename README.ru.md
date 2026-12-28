# SSDamn Fast

**DeepSeek-V4.1-Flash, модель на 260 ГБ, со скоростью 55–65 токенов в секунду на одной видеокарте 16 ГБ, 64 ГБ оперативки и двух обычных SSD PCIe 4.0.**

[English version](README.md)

Это форк [SSDamn](https://github.com/selimsengil/ssdamn), а SSDamn — это [Basalt](https://github.com/jesdga95/basalt) для ПК, где MoE-модель не помещается в память. Сам движок —
их работа. Но на таком ПК, как описан ниже, он всё равно большую часть времени ждёт SSD. Форк добавляет два способа ждать меньше:

- **Два SSD без RAID.** Половина экспертов модели копируется на второй диск, и движок читает каждого эксперта сразу с обоих. Диски могут быть разных моделей, размеров и с разными
  файловыми системами. Ответы не меняются.
- **Пропуск экспертов по весу.** SSDamn уже умеет пропускать экспертов по порядковому номеру. Здесь эксперт пропускается, только если почти не влияет на свой токен, а если его пришлось
  бы читать с SSD, то чуть охотнее. Так и быстрее, *и* ближе к полной модели, чем пропуск по номеру, но ответы это всё же меняет.

## Результаты

| Режим | SSDamn, один SSD | Этот форк, два SSD | Отклонение от полной модели (KLD, меньше — лучше) |
|---|---:|---:|---|
| `exact` | 19,6 ток/с | **26,5 ток/с** | 0,413, одинаково |
| `fast` | 38,5 ток/с ¹ | **55,1 ток/с** | было 0,476, стало **0,452** |
| `faster` | | **65,0 ток/с** | 0,495 |

¹ Собственные флаги SSDamn с потерей точности: `--route-prior 0.1 --route-tail-skip 3`. Первый столбец измерен на этой же сборке с выключенными добавками.

**В реальной работе:** 12,9 часа в режиме `fast` под агентом для кода, 1124 запроса и 734 388 написанных токенов, в среднем **63,2 ток/с**.

ПК: RTX 5080 16 ГБ (PCIe 5.0 x8, на ней же рабочий стол), Ryzen 7 9800X3D, 64 ГБ DDR5-6000, Kingston FURY Renegade и Kingston NV3 по 1 ТБ. Скорости в таблице — одиночные прогоны по два
коротких ответа, разница в несколько ток/с — это шум. Методика, все прогоны и то, что не помогло: [замеры](docs/benchmarks/fast-mode.md) (на английском).

> [!IMPORTANT]
> `fast` и `faster` меняют точность на скорость, `exact` — никогда. Для сравнения ответов и тестов модели берите `exact`.

## Подойдёт ли вам

| Ваш ПК | Что брать |
|---|---|
| DeepSeek не помещается в оперативку, SSD отдельные, разные или с btrfs | **этот форк** |
| Два быстрых NVMe, которые можно объединить в страйп, на ext4, xfs или ntfs3 | [SSDamn](https://github.com/selimsengil/ssdamn) с прямым путём: у его автора 57 ток/с без всяких пропусков |
| Модель целиком помещается в оперативку и видеопамять | [Basalt](https://github.com/jesdga95/basalt) |

Чтение с двух дисков работает только в Linux. Пропуск по весу к системе не привязан, но проверен тоже только в Linux.

## Быстрый старт

Нужно то же, что и [для SSDamn](docs/low-ram.md#install-it-on-linux): карта RTX 50, драйвер R580 или новее, CUDA 13, CMake 3.30+, Ninja и GCC 13+. Рассчитывайте на 64 ГБ оперативки,
260 ГБ на первом SSD и 62 ГиБ на втором.

```sh
# 1. сборка
git clone https://github.com/SmokingAirLinesTG/ssdamn-fast
cd ssdamn-fast
cmake --preset release -DBASALT_MODELS="deepseek41"
cmake --build --preset release        # мало оперативки: добавьте -j 4
bin/ssdamn doctor

# 2. модель, 260 ГБ
uv tool run --from huggingface-hub hf download jesdga/DeepSeek-V4.1-Flash-1214-Basalt \
    DeepSeek-V4.1-Flash-1214-UD-IQ1_M.basalt --local-dir models

# 3. половина экспертов на второй SSD: один раз, по желанию
python3 tools/second_drive.py make  models/DeepSeek-V4.1-Flash-1214-UD-IQ1_M.basalt /mnt/ssd2/deepseek.half
python3 tools/second_drive.py check models/DeepSeek-V4.1-Flash-1214-UD-IQ1_M.basalt /mnt/ssd2/deepseek.half

# 4. запуск
SSDAMN_SECOND=/mnt/ssd2/deepseek.half tools/deepseek-fast.sh models/DeepSeek-V4.1-Flash-1214-UD-IQ1_M.basalt fast
```

Режимы: `exact`, `fast` и `faster`. Сервер отвечает по API OpenAI и Anthropic на <http://127.0.0.1:8080>, там же веб-консоль. Root и модуль ядра не нужны. Остальные флаги уходят серверу,
например `--port 9000` или `--vision dynamic`. Если второй диск используется, в журнале будет строка `experts are read from two drives`.

Скрипт оставляет системе 14 ГиБ оперативки и завершает движок, если свободно меньше 4 ГиБ. Как поменять эти пределы и настроить режимы под себя: [fast mode](docs/fast-mode.md) (на английском).

## Состояние

Измерено на одном ПК с одним паком. Не проверялись: другие видеокарты, Windows, другие модели и второй диск вместе с прямым путём SSDamn (`--drive-map`).

Полезнее всего результаты с других ПК, хорошие и плохие: `tools/fast_bench/speed.sh PACK.basalt fast` печатает то, что можно приложить к
[issue](https://github.com/SmokingAirLinesTG/ssdamn-fast/issues).

## Благодарности и лицензия

Движок сделали [SSDamn](https://github.com/selimsengil/ssdamn) (selimsengil) и [Basalt](https://github.com/jesdga95/basalt) (Jesús Gulfo и участники): если форк пригодился, поддержите сначала их.
Модель — [DeepSeek](https://huggingface.co/deepseek-ai), квантизация UD-IQ1_M — [Unsloth](https://huggingface.co/unsloth). Изменения сделаны с помощью [Claude Code](https://claude.com/claude-code).

Лицензия [MIT](LICENSE), как у SSDamn и Basalt. Модуль ядра в `tools/direct`, который форку не нужен, — GPL-2.0. У моделей свои лицензии.
