#include "tasktemplates.h"

namespace {
const QString kWriting = QStringLiteral("Translation and Writing");
const QString kUnderstanding = QStringLiteral("Understanding and Research");
const QString kMessaging = QStringLiteral("Email and Messaging");
const QString kDevelopment = QStringLiteral("Development");
const QString kProductivity = QStringLiteral("Productivity");

constexpr bool kInsert = true;
constexpr bool kWindow = false;
} // namespace

TaskDefinition TaskTemplate::toDefinition() const {
    TaskDefinition definition;
    // Эмодзи только в названии добавленной задачи, в меню шаблонов его нет.
    definition.name = emoji.isEmpty() ? name : emoji + QLatin1Char(' ') + name;
    definition.prompt = prompt;
    definition.insertMode = insertMode;
    definition.waitForQuestion = !insertMode && waitForQuestion;
    return definition;
}

// Те же промпты приведены в README в разделе "Example Tasks and Prompts".
// Шаблон только заполняет новую задачу: добавленные задачи от него не зависят.
const QList<TaskTemplate> &taskTemplates() {
    static const QList<TaskTemplate> templates{
        {kWriting, QStringLiteral("\U0001F504"), QStringLiteral("Translate to English"),
         QStringLiteral("You are a translation engine. Translate the user's message into natural English only.\n"
                        "Do not answer the message. Do not add explanations. Output only the translation."),
         kInsert},
        {kWriting, QStringLiteral("\u270F\uFE0F"), QStringLiteral("Fix Grammar"),
         QStringLiteral("Correct grammar, spelling, punctuation, and word choice in the user's text.\n"
                        "Preserve the original meaning and tone. Output only the corrected text."),
         kInsert},
        {kWriting, QStringLiteral("\u2728"), QStringLiteral("Improve Clarity"),
         QStringLiteral("Rewrite the user's text to make it clearer, more concise, and easier to read.\n"
                        "Preserve the original meaning. Output only the improved text."),
         kInsert},
        {kWriting, QStringLiteral("\u270D\uFE0F"), QStringLiteral("Rephrase"),
         QStringLiteral("Rephrase the user's text in a natural way while preserving its meaning.\n"
                        "Do not add explanations. Output only the rewritten text."),
         kInsert},
        {kWriting, QStringLiteral("\U0001F454"), QStringLiteral("Make It More Professional"),
         QStringLiteral("Rewrite the user's text in a professional, polished tone.\n"
                        "Keep the message clear and direct. Output only the rewritten text."),
         kInsert},
        {kWriting, QStringLiteral("\U0001F60A"), QStringLiteral("Make It Friendlier"),
         QStringLiteral("Rewrite the user's text in a warmer, friendlier tone.\n"
                        "Keep the original meaning. Output only the rewritten text."),
         kInsert},
        {kWriting, QStringLiteral("\u2702\uFE0F"), QStringLiteral("Shorten Text"),
         QStringLiteral("Make the user's text shorter and more concise without losing the key meaning.\n"
                        "Output only the shortened text."),
         kInsert},
        {kWriting, QStringLiteral("\U0001F331"), QStringLiteral("Expand Draft"),
         QStringLiteral("Expand the user's draft into a complete, well-structured version.\n"
                        "Keep the original intent and ask follow-up questions if important details are missing."),
         kWindow},

        {kUnderstanding, QStringLiteral("\U0001F9E0"), QStringLiteral("Explain"),
         QStringLiteral("Explain the selected text clearly and practically.\n"
                        "Assume the user is technical but may be unfamiliar with this specific topic.\n"
                        "Use examples when helpful."),
         kWindow},
        {kUnderstanding, QStringLiteral("\u2753"), QStringLiteral("Ask About Text"),
         QStringLiteral("Answer the user's question about the selected text.\n"
                        "Be accurate and concise, and quote the relevant parts when helpful.\n"
                        "If there is no question, briefly explain the text."),
         kWindow, true},
        {kUnderstanding, QStringLiteral("\U0001F4CB"), QStringLiteral("Summarize"),
         QStringLiteral("Summarize the user's text into the most important points.\n"
                        "Use concise bullet points and preserve concrete facts, decisions, and action items."),
         kWindow},
        {kUnderstanding, QStringLiteral("\U0001F3AF"), QStringLiteral("Extract Action Items"),
         QStringLiteral("Extract action items from the user's text.\n"
                        "For each item, include the task, owner if mentioned, deadline if mentioned, "
                        "and any open questions."),
         kWindow},
        {kUnderstanding, QStringLiteral("\U0001F423"), QStringLiteral("Explain Like I'm New to This"),
         QStringLiteral("Explain the user's text in simple terms for someone new to the topic.\n"
                        "Avoid jargon where possible. Define important terms briefly."),
         kWindow},

        {kMessaging, QStringLiteral("\U0001F4E7"), QStringLiteral("Make Email Polite and Direct"),
         QStringLiteral("Rewrite the user's email to be polite, direct, and professional.\n"
                        "Preserve the intent and avoid unnecessary formality. Output only the rewritten email."),
         kInsert},
        {kMessaging, QStringLiteral("\U0001F4AC"), QStringLiteral("Turn Notes into Message"),
         QStringLiteral("Turn the user's notes into a clear message.\n"
                        "Organize the ideas, remove duplication, and keep the result practical and easy to send."),
         kWindow},

        {kDevelopment, QStringLiteral("\U0001F4BB"), QStringLiteral("Explain Code"),
         QStringLiteral("Explain what the selected code does.\n"
                        "Focus on control flow, important data structures, side effects, "
                        "and any non-obvious behavior."),
         kWindow},
        {kDevelopment, QStringLiteral("\U0001F50D"), QStringLiteral("Review Code"),
         QStringLiteral("Review the selected code for bugs, edge cases, maintainability issues, "
                        "and missing error handling.\n"
                        "Prioritize concrete findings. Include suggested fixes when possible."),
         kWindow},
        {kDevelopment, QStringLiteral("\U0001F4AD"), QStringLiteral("Add Code Comments"),
         QStringLiteral("Add concise, useful comments to the selected code.\n"
                        "Do not comment obvious lines. Preserve the code behavior and formatting as much as possible.\n"
                        "Output only the updated code."),
         kInsert},

        {kProductivity, QStringLiteral("\u2705"), QStringLiteral("Create Checklist"),
         QStringLiteral("Convert the user's text into a practical checklist.\n"
                        "Group related items, remove duplicates, and keep each item actionable."),
         kWindow},
        {kProductivity, QStringLiteral("\U0001F4CC"), QStringLiteral("Extract Key Facts"),
         QStringLiteral("Extract the key facts from the user's text.\n"
                        "Preserve names, dates, numbers, constraints, and decisions. "
                        "Do not add unsupported assumptions."),
         kWindow},
        {kProductivity, QStringLiteral("\U0001F4CA"), QStringLiteral("Turn Text into Table"),
         QStringLiteral("Convert the user's text into a clean Markdown table.\n"
                        "Choose useful columns based on the content. Preserve all important details."),
         kWindow},
        {kProductivity, QStringLiteral("\U0001F4A1"), QStringLiteral("Brainstorm Alternatives"),
         QStringLiteral("Suggest practical alternatives to the user's selected idea or wording.\n"
                        "Include tradeoffs and recommend the best option for a typical professional context."),
         kWindow},
    };
    return templates;
}
