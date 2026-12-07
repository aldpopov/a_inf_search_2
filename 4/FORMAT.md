# Бинарный формат BIDX v1 (little-endian)

Расширяемость: version_major/minor, flags, reserved-поля в записях,
отдельные секции по offset. В ЛР5+ можно добавить позиции/TF, не ломая
читатели старых файлов (новые флаги + новые секции).

## File header — 64 байта

| Offset | Size | Type   | Имя              | Значение |
|--------|------|--------|------------------|----------|
| 0      | 4    | char[4]| magic            | 'B','I','D','X' |
| 4      | 2    | u16    | version_major    | 1 |
| 6      | 2    | u16    | version_minor    | 0 |
| 8      | 4    | u32    | flags            | bit0=stemmed; остальное 0 (позиции и т.п. — позже) |
| 12     | 4    | u32    | n_docs           | |
| 16     | 4    | u32    | n_terms          | |
| 20     | 8    | u64    | docs_offset      | от начала файла |
| 28     | 8    | u64    | terms_offset     | |
| 36     | 8    | u64    | postings_offset  | |
| 44     | 8    | u64    | strings_offset   | |
| 52     | 8    | u64    | reserved0        | 0 |
| 60     | 4    | u32    | reserved1        | 0 |

## Docs (прямой индекс) — n_docs × 16 байт, с docs_offset

| Offset | Size | Type | Имя |
|--------|------|------|-----|
| 0      | 4    | u32  | title_off  (в string pool) |
| 4      | 4    | u32  | url_off |
| 8      | 4    | u32  | source_off |
| 12     | 4    | u32  | reserved (=0; позже length/timestamp) |

doc_id = индекс записи 0..n_docs-1.

## Terms (словарь, лексикографически по строке терма) — n_terms × 16 байт

| Offset | Size | Type | Имя |
|--------|------|------|-----|
| 0      | 4    | u32  | term_off (string pool) |
| 4      | 4    | u32  | df |
| 8      | 4    | u32  | postings_rel (байт от postings_offset) |
| 12     | 4    | u32  | reserved (=0; позже cf / positions_off) |

Поиск терма: binary search по strcmp строк в pool.

## Postings — с postings_offset

Конкатенация списков. Для терма с df: df штук u32 doc_id, **по возрастанию**.
(Позже: чередование с позициями при flags.)

## String pool — с strings_offset

UTF-8 C-строки с завершающим '\0'. Все *_off — байтовый сдвиг от начала pool.