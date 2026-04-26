import { OrderForm } from "@/components/OrderForm";

export default function Home() {
  return (
    <div className="relative flex min-h-dvh flex-1 flex-col">
      <div
        aria-hidden
        className="pointer-events-none absolute inset-0 grid-bg"
      />

      <header className="relative z-10 mx-auto flex w-full max-w-6xl items-center justify-between px-6 py-6">
        <div className="flex items-center gap-2">
          <div className="h-8 w-8 rounded-lg bg-gradient-to-br from-[var(--neon-cyan)] via-[var(--neon-purple)] to-[var(--neon-pink)] neon-pulse" />
          <span className="font-mono text-sm tracking-widest text-zinc-300">
            vibe.orders
          </span>
        </div>
        <a
          href="#form"
          className="rounded-full border border-white/10 bg-white/5 px-4 py-2 text-sm text-zinc-200 transition hover:border-[var(--neon-cyan)] hover:text-white"
        >
          Оставить заявку →
        </a>
      </header>

      <main className="relative z-10 mx-auto flex w-full max-w-6xl flex-1 flex-col gap-24 px-6 py-12">
        <section className="flex flex-col items-start gap-8 pt-8 sm:pt-16">
          <span className="rounded-full border border-white/10 bg-white/5 px-3 py-1 font-mono text-xs uppercase tracking-widest text-zinc-400">
{"// open for projects"}
          </span>
          <h1 className="text-5xl font-bold leading-[1.05] tracking-tight sm:text-7xl">
            Сделаю твой проект.
            <br />
            <span className="neon-text">В вайбе.</span>
          </h1>
          <p className="max-w-2xl text-lg leading-8 text-zinc-400">
            Сайты, телеграм-боты, мини-приложения, автоматизация. Опиши, что
            нужно — я отвечу в течение дня. Никакой воды, никакого корпоратива.
          </p>
          <div className="flex flex-wrap gap-3 text-sm">
            {[
              "Лендинги",
              "Telegram-боты",
              "Web-приложения",
              "Интеграции / API",
              "MVP за неделю",
            ].map((tag) => (
              <span
                key={tag}
                className="rounded-full border border-[var(--neon-purple)]/30 bg-[var(--neon-purple)]/10 px-3 py-1 text-zinc-200"
              >
                {tag}
              </span>
            ))}
          </div>
        </section>

        <section
          id="form"
          className="grid grid-cols-1 gap-10 lg:grid-cols-[1fr_1.2fr]"
        >
          <div className="flex flex-col gap-6">
            <h2 className="text-3xl font-semibold tracking-tight sm:text-4xl">
              Оставь <span className="neon-text">заявку</span>
            </h2>
            <p className="text-zinc-400">
              Заполни форму — заявка сразу прилетит мне в Telegram. Отвечу как
              только увижу.
            </p>
            <ul className="flex flex-col gap-3 text-sm text-zinc-400">
              <li className="flex items-start gap-3">
                <span className="mt-1 h-2 w-2 rounded-full bg-[var(--neon-cyan)] shadow-[0_0_10px_var(--neon-cyan)]" />
                Бесплатная оценка проекта
              </li>
              <li className="flex items-start gap-3">
                <span className="mt-1 h-2 w-2 rounded-full bg-[var(--neon-pink)] shadow-[0_0_10px_var(--neon-pink)]" />
                Прозрачные сроки и фикс-цена
              </li>
              <li className="flex items-start gap-3">
                <span className="mt-1 h-2 w-2 rounded-full bg-[var(--neon-purple)] shadow-[0_0_10px_var(--neon-purple)]" />
                Можно начать с MVP, дальше — по итогу
              </li>
            </ul>
          </div>

          <OrderForm />
        </section>
      </main>

      <footer className="relative z-10 mx-auto w-full max-w-6xl px-6 py-10 text-center font-mono text-xs text-zinc-600">
        © {new Date().getFullYear()} vibe.orders — built with Next.js
      </footer>
    </div>
  );
}
