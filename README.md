# vibe.orders

Лендинг с формой заявок для приёма заказов на разработку. Уведомления о новых заявках приходят в Telegram.

Стек: Next.js 16 (App Router) + Tailwind CSS 4 + TypeScript. Деплой — Vercel.

## Возможности

- Форма заявки с полями: имя, контакт, тип проекта, бюджет, срок, описание
- POST-эндпоинт `/api/orders` валидирует данные и шлёт сообщение в Telegram
- Honeypot-поле от спам-ботов
- Тёмный неоновый дизайн в «вайб»-стиле

## Локальный запуск

```bash
npm install
cp .env.example .env.local
# заполни TELEGRAM_BOT_TOKEN и TELEGRAM_CHAT_ID
npm run dev
```

Сайт откроется на http://localhost:3000.

## Настройка Telegram-уведомлений

1. Открой Telegram, найди [@BotFather](https://t.me/BotFather), отправь `/newbot` и пройди шаги. Скопируй токен — это `TELEGRAM_BOT_TOKEN`.
2. Отправь своему новому боту любое сообщение (например, `/start`).
3. Открой в браузере `https://api.telegram.org/bot<TOKEN>/getUpdates` (подставив токен) и найди `chat.id` — это `TELEGRAM_CHAT_ID`.
4. Добавь оба значения в `.env.local` локально и в Project Settings → Environment Variables в Vercel для продакшена.

> Если хочешь, чтобы заявки падали в группу — добавь бота в группу, разреши ему читать сообщения, отправь любое сообщение, и `chat.id` группы появится в `getUpdates` (он отрицательный).

## Деплой на Vercel

1. Создай проект в Vercel из этого репозитория.
2. В Settings → Environment Variables добавь `TELEGRAM_BOT_TOKEN` и `TELEGRAM_CHAT_ID`.
3. Vercel сам соберёт и задеплоит при пуше в `main`.

## Структура

- `src/app/page.tsx` — главная страница (hero + форма)
- `src/components/OrderForm.tsx` — клиентский компонент формы
- `src/app/api/orders/route.ts` — API-эндпоинт, отправляющий уведомления в Telegram
- `src/app/globals.css` — стили (неоновые градиенты, glassmorphism, анимации)

## Скрипты

- `npm run dev` — dev-сервер
- `npm run build` — production-сборка
- `npm run start` — запуск собранного приложения
- `npm run lint` — ESLint
