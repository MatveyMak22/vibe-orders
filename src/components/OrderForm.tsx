"use client";

import { useState } from "react";

type Status =
  | { state: "idle" }
  | { state: "submitting" }
  | { state: "success" }
  | { state: "error"; message: string };

const projectTypes = [
  "Сайт / лендинг",
  "Telegram-бот",
  "Web-приложение",
  "Интеграция / API",
  "Другое",
];

const budgets = [
  "До 10к ₽",
  "10–30к ₽",
  "30–100к ₽",
  "100к+ ₽",
  "Не знаю / обсудим",
];

const deadlines = ["Срочно (1-3 дня)", "1-2 недели", "1 месяц+", "Не горит"];

export function OrderForm() {
  const [status, setStatus] = useState<Status>({ state: "idle" });

  async function onSubmit(e: React.FormEvent<HTMLFormElement>) {
    e.preventDefault();
    if (status.state === "submitting") return;

    const form = e.currentTarget;
    const data = Object.fromEntries(new FormData(form).entries());

    setStatus({ state: "submitting" });
    try {
      const res = await fetch("/api/orders", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify(data),
      });
      if (!res.ok) {
        const body = await res.json().catch(() => ({}));
        throw new Error(body.error || "Не удалось отправить заявку");
      }
      setStatus({ state: "success" });
      form.reset();
    } catch (err) {
      setStatus({
        state: "error",
        message: err instanceof Error ? err.message : "Ошибка отправки",
      });
    }
  }

  if (status.state === "success") {
    return (
      <div className="glass flex flex-col items-start gap-4 rounded-2xl p-8">
        <div className="text-3xl">✨</div>
        <h3 className="text-2xl font-semibold">Заявка ушла!</h3>
        <p className="text-zinc-400">
          Уведомление прилетело мне в Telegram. Свяжусь с тобой как можно
          скорее.
        </p>
        <button
          type="button"
          onClick={() => setStatus({ state: "idle" })}
          className="mt-2 rounded-full border border-white/10 bg-white/5 px-4 py-2 text-sm text-zinc-200 transition hover:border-[var(--neon-cyan)]"
        >
          Отправить ещё одну
        </button>
      </div>
    );
  }

  const submitting = status.state === "submitting";

  return (
    <form
      onSubmit={onSubmit}
      className="glass flex flex-col gap-5 rounded-2xl p-6 sm:p-8"
    >
      <div className="grid grid-cols-1 gap-5 sm:grid-cols-2">
        <Field label="Имя" name="name" placeholder="Как тебя зовут" required />
        <Field
          label="Контакт"
          name="contact"
          placeholder="@telegram, email или телефон"
          required
        />
      </div>

      <Select label="Тип проекта" name="projectType" options={projectTypes} />

      <div className="grid grid-cols-1 gap-5 sm:grid-cols-2">
        <Select label="Бюджет" name="budget" options={budgets} />
        <Select label="Срок" name="deadline" options={deadlines} />
      </div>

      <div className="flex flex-col gap-2">
        <label className="font-mono text-xs uppercase tracking-widest text-zinc-400">
          Описание
        </label>
        <textarea
          name="description"
          required
          rows={5}
          placeholder="Опиши, что нужно сделать. Можно ссылки на референсы."
          className="input-neon resize-none rounded-xl px-4 py-3 text-sm text-zinc-100 placeholder:text-zinc-600"
        />
      </div>

      {/* honeypot */}
      <input
        type="text"
        name="website"
        tabIndex={-1}
        autoComplete="off"
        className="hidden"
        aria-hidden
      />

      <button
        type="submit"
        disabled={submitting}
        className="group relative mt-2 inline-flex items-center justify-center overflow-hidden rounded-full px-6 py-3 font-medium text-black transition disabled:opacity-60"
      >
        <span className="absolute inset-0 bg-gradient-to-r from-[var(--neon-cyan)] via-[var(--neon-purple)] to-[var(--neon-pink)] transition group-hover:brightness-110" />
        <span className="relative">
          {submitting ? "Отправляю..." : "Отправить заявку →"}
        </span>
      </button>

      {status.state === "error" && (
        <p className="text-sm text-red-400">{status.message}</p>
      )}

      <p className="font-mono text-[11px] uppercase tracking-wider text-zinc-500">
        Нажимая «Отправить», ты соглашаешься, что я свяжусь с тобой по
        указанному контакту.
      </p>
    </form>
  );
}

function Field({
  label,
  name,
  placeholder,
  required,
}: {
  label: string;
  name: string;
  placeholder?: string;
  required?: boolean;
}) {
  return (
    <div className="flex flex-col gap-2">
      <label className="font-mono text-xs uppercase tracking-widest text-zinc-400">
        {label}
      </label>
      <input
        type="text"
        name={name}
        placeholder={placeholder}
        required={required}
        className="input-neon rounded-xl px-4 py-3 text-sm text-zinc-100 placeholder:text-zinc-600"
      />
    </div>
  );
}

function Select({
  label,
  name,
  options,
}: {
  label: string;
  name: string;
  options: string[];
}) {
  return (
    <div className="flex flex-col gap-2">
      <label className="font-mono text-xs uppercase tracking-widest text-zinc-400">
        {label}
      </label>
      <select
        name={name}
        defaultValue=""
        required
        className="input-neon rounded-xl px-4 py-3 text-sm text-zinc-100"
      >
        <option value="" disabled>
          Выбери...
        </option>
        {options.map((opt) => (
          <option key={opt} value={opt} className="bg-[#0a0a12]">
            {opt}
          </option>
        ))}
      </select>
    </div>
  );
}
