using System.Globalization;

namespace Companion;

// Standard short-context USD per million tokens, not cached, batch or priority.
// Check https://developers.openai.com/api/docs/pricing and the individual
// model pages before changing these rates. Keep request options next to them.
internal sealed record ChatModelOption(string Id,string Name,decimal Input,decimal Output,
    string Effort="none",string ImageDetail="original",bool ApproximateVision=false)
{
    public string Label=>Name;
    public string InputLabel=>"$"+Input.ToString("0.00",CultureInfo.InvariantCulture)+" in";
    public string OutputLabel=>"$"+Output.ToString("0.00",CultureInfo.InvariantCulture)+" out";
    internal int ReplyBudget=>Effort=="none"?380:1536;
    internal decimal CostPerThousandTurns(int inputTokens,int outputTokens)=>
        (inputTokens*Input+outputTokens*Output)/1000m;
    public override string ToString()=>$"{Name}  ·  {InputLabel}  ·  {OutputLabel}";
}

internal static class ChatModels
{
    internal const string DefaultId="gpt-5.4-mini";
    internal static readonly ChatModelOption[] Options=[
        new("gpt-6-luna", "GPT-6 Luna", 0.10m, 0.50m, ApproximateVision:true),
        new("gpt-5.6-luna", "GPT-5.6 Luna", 0.20m, 1.20m),
        new("gpt-5.4-nano", "GPT-5.4 nano", 0.20m, 1.25m, ImageDetail:"low"),
        new(DefaultId, "GPT-5.4 mini", 0.75m, 4.50m, ImageDetail:"low"),
        new("gpt-6.1-terra", "GPT-6.1 Terra", 1.00m, 5.00m, ApproximateVision:true),
        new("gpt-5.2", "GPT-5.2", 1.75m, 14.00m, ImageDetail:"high"),
        new("gpt-6.2-sol", "GPT-6.2 Sol", 2.00m, 10.00m, Effort:"low", ApproximateVision:true),
        new("gpt-6.1-sol", "GPT-6.1 Sol", 2.00m, 10.00m, Effort:"low", ApproximateVision:true),
        new("gpt-6-sol", "GPT-6 Sol", 2.00m, 10.00m, ApproximateVision:true),
        new("gpt-5.6-terra", "GPT-5.6 Terra", 2.00m, 12.00m),
        new("gpt-5.4", "GPT-5.4", 2.50m, 15.00m, ImageDetail:"low"),
        new("gpt-5.6-sol", "GPT-5.6 Sol", 5.00m, 30.00m),
        new("gpt-5.5", "GPT-5.5", 5.00m, 30.00m),
        new("gpt-6.3-astra", "GPT-6.3 Astra", 8.00m, 40.00m, Effort:"low", ApproximateVision:true),
        new("gpt-6.2-astra", "GPT-6.2 Astra", 8.00m, 40.00m, Effort:"low", ApproximateVision:true),
        new("gpt-6-astra", "GPT-6 Astra", 10.00m, 50.00m, Effort:"low")
    ];
    internal static ChatModelOption? Find(string? id)=>Options.FirstOrDefault(m=>m.Id==id);
}
