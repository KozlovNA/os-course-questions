# Как связаны List, Page и free_classes в JOS

**Класс размера хранится в `Page.class`.** Индекс `i` в массиве `free_classes[i]` выбирает список блоков этого класса. В `List` есть только связи с соседями. Такой способ организации данных называется **интрузивным двусвязным списком**.

## 1. Почему в List видны только ссылки на List?

В [inc/env.h:49](/home/starman/jos-os-course/inc/env.h#L49) структура содержит два указателя:

```c
struct List {
    struct List *next;
    struct List *prev;
};
```

Звёздочка означает, что поле хранит адрес другого элемента. На x86-64 два указателя занимают 16 байт независимо от длины списка. При создании одного узла соседние узлы автоматически не создаются.

## 2. Где хранятся данные?

В [kern/pmap.h:81](/home/starman/jos-os-course/kern/pmap.h#L81) элемент списка встроен в каждый дескриптор блока памяти.

```c
struct Page {
    struct List head; /* This should be first member */
    struct Page *left, *right, *parent;
    enum PageState state;
    union {
        struct {
            uint32_t refc;
            uintptr_t class : CLASS_BASE;
            uintptr_t addr : sizeof(uintptr_t) * 8 - CLASS_BASE;
        };
        struct Page *phy;
    };
};
```

| Поле | Назначение для физического блока |
|---|---|
| `head` | Связи с соседями по списку |
| `left` и `right` | Потомки в дереве |
| `parent` | Родитель в дереве |
| `state` | Состояние блока |
| `refc` | Счётчик ссылок |
| `class` | Класс размера блока |
| `addr` | Номер начальной физической страницы |

```text
       struct Page A            struct Page B
     ┌────────────────┐       ┌────────────────┐
     │ head.next ─────┼──────>│ head           │
     │ head           │<──────┼─ head.prev     │
     ├────────────────┤       ├────────────────┤
     │ left, right    │       │ left, right    │
     │ parent         │       │ parent         │
     │ state, refc    │       │ state, refc    │
     │ class = 2      │       │ class = 2      │
     │ addr           │       │ addr           │
     └────────────────┘       └────────────────┘
```

Здесь показаны две связи между соседями — `A.head.next = &B.head` и `B.head.prev = &A.head`.

## 3. Почему head должен быть первым полем?

В C адрес структуры совпадает с адресом её первого поля. Пусть дескриптор `Page` начинается по адресу `0x1000`. Тогда на x86-64 при указанном порядке полей получим:

```text
0x1000      head.next
0x1008      head.prev
0x1010      left
0x1018      right
0x1020      parent
```

```c
(void *)page == (void *)&page->head;  // true

struct List *item = &page->head;
struct Page *same_page = (struct Page *)item;
```

Копирования не происходит. Меняется тип указателя, через который мы обращаемся к памяти. Так работает [приведение в pmap.c:477](/home/starman/jos-os-course/kern/pmap.c#L477).

**Важно.** Обратное преобразование допустимо для встроенного `Page.head`. У служебной головы `free_classes[i]` нет содержащего её объекта `Page`.

## 4. Где находятся списки классов размеров?

В [kern/pmap.c:25](/home/starman/jos-os-course/kern/pmap.c#L25) объявлен массив голов двусвязных списков:

```c
static struct List free_classes[MAX_CLASS];
```

Пример состояния аллокатора. Для простоты на схеме опущено замыкание списков в кольцо.

```text
free_classes
[0] ⇄ Page(4 КиБ) ⇄ Page(4 КиБ) ⇄ Page(4 КиБ)
[1] ⇄ Page(8 КиБ) ⇄ Page(8 КиБ)
[2] ⇄ Page(16 КиБ)
[3]   пусто
[4] ⇄ Page(64 КиБ) ⇄ Page(64 КиБ)
...
```

Размер блока в байтах равен `4096 * (1ULL << class)`. Голова `free_classes[2]` занимает столько же памяти, сколько и `free_classes[0]`. Различается размер физических блоков, которые описывают элементы этих списков.

## 5. Как блок попадает в соответствующий список?

В [pmap.c:250](/home/starman/jos-os-course/kern/pmap.c#L250) индекс выбирается по классу самого блока:

```c
if (node->state == ALLOCATABLE_NODE)
    list_append(&free_classes[node->class], (struct List *)node);
```

Для блока размером 16 КиБ поле `node->class` равно 2. Поэтому вызов равносилен следующему:

```c
list_append(&free_classes[2], &node->head);
```

[list_append()](/home/starman/jos-os-course/kern/pmap.c#L84) вставляет новый узел сразу после головы.

```text
До       free_classes[2] ⇄ Page A ⇄ Page B
После    free_classes[2] ⇄ Page C ⇄ Page A ⇄ Page B
```

## 6. Как происходит обход списка?

Фрагмент [dump_memory_lists()](/home/starman/jos-os-course/kern/pmap.c#L462) в сокращённом виде:

```c
struct List *head = &free_classes[class];

for (struct List *item = head->next;
     item != head;
     item = item->next) {
    struct Page *page = (struct Page *)item;
    assert(page->class == class);
}
```

1. `head` указывает на служебную голову выбранного класса.
2. `head->next` даёт первый элемент или саму голову, если список пуст.
3. Условие `item != head` останавливает обход при возвращении к голове. Именно оно защищает от преобразования служебной головы в `Page *`.
4. Приведение `(struct Page *)item` открывает доступ к дескриптору.
5. `assert` проверяет совпадение класса блока с индексом списка.
6. `item = item->next` переводит нас к следующему узлу.

У пустого списка оба указателя замкнуты на голову. Поэтому [list_empty()](/home/starman/jos-os-course/kern/pmap.c#L71) достаточно проверить `list->next == list`.

## 7. Зачем одновременно нужны дерево и списки?

Один объект `Page` может участвовать в обеих структурах одновременно.

```text
struct Page
├── head.next, head.prev   → двусвязный список
├── left, right, parent    → бинарное дерево
└── class, addr, refc, state
```

- **Дерево** помогает найти блок по физическому адресу, разделить его или объединить с соседней половиной.
- **Списки** позволяют сразу начать поиск со свободных блоков подходящего размера.

Например, для выделения 16 КиБ [alloc_page()](/home/starman/jos-os-course/kern/pmap.c#L516) начинает поиск с `free_classes[2]`. Если подходящего блока нет, проверяет следующие классы и при необходимости делит более крупный блок.

**Кратко для защиты.** `List` связывает соседей. `Page` описывает блок и содержит `List` первым полем. `free_classes[i]` — служебная голова списка свободных блоков размером `4096 × 2ⁱ` байт. У каждого такого блока `Page.class == i`.
