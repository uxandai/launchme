# A local model for the assistant (Ollama)

The assistant can answer from a model on the player's own computer, through [Ollama](https://ollama.com).
Settings, Assistant, AI model, provider "Ollama".

## Models
The page asks the server what it has (`/api/tags`, `/api/ps`) and lists models worth having, the recommended one
first. The recommendation is the largest that fits the graphics card with room for the conversation; on Apple
silicon, where the card shares the memory, the largest that leaves half of it to everything else. Models this
computer cannot hold are left out. One press downloads a model (`/api/pull`, with a bar; the same press cancels it, and
the next one goes on from there) and gives it to the assistant. Other chat models on the server are listed below.

All of them are quantized builds. The list lives in `src/net/ollama.cpp` (`offers()`).

| Model | Download | For cards with |
| --- | --- | --- |
| Qwen 3.5 2B | 1.9 GB | 3 GB, or the processor |
| Ministral 3 3B | 3.0 GB | 4 GB |
| Gemma 4 E2B | 4.3 GB | 6 GB |
| Gemma 4 E4B | 6.1 GB | 8 GB |
| Gemma 4 12B | 7.2 GB | 12 GB |
| Gemma 4 26B | 16 GB | 24 GB |

Ollama keeps models in its own folder. To keep them on another disk, set `OLLAMA_MODELS` for the server (or the folder
in Ollama's own settings).

On a Mac, Ollama's plain tags (`gemma4:e2b`) fetch builds in Apple's MLX format. The list names GGUF builds, which are
the same everywhere and smaller; an MLX model already on the server works as well.

## Memory and games
"The model's memory" says how much it takes now and frees it at once. While a game runs, "The model during a game" decides:

- **Frees memory, back when you chat** (default): the model leaves memory as the game starts.
- **Frees memory, back after the game**: the same, and it is loaded again when the last game ends.
- **Stays in memory**.

Starting the game never waits for this. Only the assistant's own model is freed, never another program's. Her
conversations, notes, play history and play time are files of the launcher and have nothing to do with the model.
During a game nothing the assistant does on her own wakes it (greetings come from her offline words, summaries and
translations wait); a message written to her does, and the model leaves a minute after the answer.
This concerns a server on this computer only.

## Fast answers
A small model reads the full description of the assistant (about 7,000 tokens) for up to a minute and follows it badly.
With "Fast answers" on (default), a model on this computer or in the home network gets a short one of about 500 tokens
(`src/net/companion_prompt_brief.cpp`) and two tools. Measured on an M1 with 16 GB, second message of a
conversation, time to the first word and to the whole answer:

| Model | Short | Full |
| --- | --- | --- |
| Gemma 4 E2B | 0.5 s, 2.7 s | 0.5 s, 9.3 s |
| Gemma 4 E4B | 0.6 s, 4.3 s | 0.5 s, 11.9 s |
| Qwen 3.5 4B | 1.0 s, 4.6 s | 1.5 s, 41.9 s |

The first message after loading takes longer, to its first word 8 to 13 s with the short description and 9 to 33 s with the full
one.
Models that can think are asked not to, answers are streamed, and the context window grows only as far as the
conversation needs. The assistant's diagnostics (menu in the chat) show the first word, speed and loading time.
