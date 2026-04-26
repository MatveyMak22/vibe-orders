import { NextRequest } from "next/server";

export const runtime = "nodejs";

type OrderPayload = {
  name?: string;
  contact?: string;
  projectType?: string;
  budget?: string;
  deadline?: string;
  description?: string;
  website?: string; // honeypot
};

function escapeMarkdown(value: string): string {
  // Telegram MarkdownV2 reserved characters
  return value.replace(/([_*[\]()~`>#+\-=|{}.!\\])/g, "\\$1");
}

function formatMessage(p: OrderPayload): string {
  const fields: Array<[string, string | undefined]> = [
    ["👤 Имя", p.name],
    ["📞 Контакт", p.contact],
    ["🛠 Тип", p.projectType],
    ["💰 Бюджет", p.budget],
    ["⏱ Срок", p.deadline],
  ];

  const header = "🚀 *Новая заявка с vibe\\.orders*";
  const meta = fields
    .filter(([, value]) => value)
    .map(([label, value]) => `${label}: ${escapeMarkdown(value as string)}`)
    .join("\n");
  const description = p.description
    ? `\n\n📝 *Описание:*\n${escapeMarkdown(p.description)}`
    : "";

  return `${header}\n\n${meta}${description}`;
}

async function sendTelegram(text: string): Promise<void> {
  const token = process.env.TELEGRAM_BOT_TOKEN;
  const chatId = process.env.TELEGRAM_CHAT_ID;

  if (!token || !chatId) {
    console.warn(
      "[orders] TELEGRAM_BOT_TOKEN or TELEGRAM_CHAT_ID not set — skipping Telegram notification.",
    );
    return;
  }

  const res = await fetch(
    `https://api.telegram.org/bot${token}/sendMessage`,
    {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({
        chat_id: chatId,
        text,
        parse_mode: "MarkdownV2",
        disable_web_page_preview: true,
      }),
    },
  );

  if (!res.ok) {
    const body = await res.text();
    throw new Error(`Telegram API error ${res.status}: ${body}`);
  }
}

export async function POST(request: NextRequest) {
  let payload: OrderPayload;
  try {
    payload = (await request.json()) as OrderPayload;
  } catch {
    return Response.json({ error: "Invalid JSON" }, { status: 400 });
  }

  // honeypot — silently accept and drop
  if (payload.website && payload.website.length > 0) {
    return Response.json({ ok: true });
  }

  const name = payload.name?.trim();
  const contact = payload.contact?.trim();
  const description = payload.description?.trim();

  if (!name || !contact || !description) {
    return Response.json(
      { error: "Заполни имя, контакт и описание" },
      { status: 400 },
    );
  }

  if (description.length > 4000) {
    return Response.json(
      { error: "Описание слишком длинное (макс 4000 символов)" },
      { status: 400 },
    );
  }

  const message = formatMessage({
    name,
    contact,
    projectType: payload.projectType?.trim(),
    budget: payload.budget?.trim(),
    deadline: payload.deadline?.trim(),
    description,
  });

  try {
    await sendTelegram(message);
  } catch (err) {
    console.error("[orders] Failed to send Telegram notification", err);
    return Response.json(
      { error: "Сервер не смог отправить уведомление. Попробуй позже." },
      { status: 502 },
    );
  }

  return Response.json({ ok: true });
}
