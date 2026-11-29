#include "providertemplates.h"

// Адреса OpenAI-совместимых эндпоинтов из официальной документации провайдеров (ноябрь 2026).
// Шаблон только заполняет поля нового провайдера: уже добавленные провайдеры от него не зависят.
const QList<ProviderTemplate> &providerTemplates() {
    static const QList<ProviderTemplate> templates{
        {QStringLiteral("OpenAI"), ProviderType::OpenAiCompatible, QStringLiteral("https://api.openai.com/v1"), false},
        {QStringLiteral("OpenRouter"), ProviderType::OpenAiCompatible, QStringLiteral("https://openrouter.ai/api/v1"), false},
        {QStringLiteral("Google Gemini"), ProviderType::OpenAiCompatible,
         QStringLiteral("https://generativelanguage.googleapis.com/v1beta/openai/"), false},
        // Слой совместимости Anthropic: часть возможностей (например, вывод рассуждений) недоступна.
        {QStringLiteral("Anthropic"), ProviderType::OpenAiCompatible, QStringLiteral("https://api.anthropic.com/v1/"), false},
        {QStringLiteral("DeepSeek"), ProviderType::OpenAiCompatible, QStringLiteral("https://api.deepseek.com"), false},
        {QStringLiteral("Groq"), ProviderType::OpenAiCompatible, QStringLiteral("https://api.groq.com/openai/v1"), false},
        {QStringLiteral("Mistral"), ProviderType::OpenAiCompatible, QStringLiteral("https://api.mistral.ai/v1"), false},
        {QStringLiteral("xAI"), ProviderType::OpenAiCompatible, QStringLiteral("https://api.x.ai/v1"), false},
        {QStringLiteral("Ollama"), ProviderType::OpenAiCompatible, QStringLiteral("http://localhost:11434/v1"), true},
        {QStringLiteral("LM Studio"), ProviderType::OpenAiCompatible, QStringLiteral("http://localhost:1234/v1"), true},
    };
    return templates;
}
