# ![logo](https://raw.githubusercontent.com/azerothcore/azerothcore.github.io/master/images/logo-github.png) AzerothCore

# mod-well-met

A module for the [Playerbots AzerothCore fork](https://github.com/mod-playerbots/azerothcore-wotlk/tree/Playerbot) and [mod-playerbots](https://github.com/mod-playerbots/mod-playerbots).

Gives bots a chance to `/hi` you when they run past, and they `/hi` back if you `/hi` them.

Works in cities, towns, and on the road. They only `/hi` when you are right next to them (trade range, not full say). One roll when a bot enters that bubble and at least one of you is moving. The same bot will not greet you again for a few minutes. If you stand still in town it is quieter than if you or they are running past.

`/hi`, `/wave`, `/greet`, and `/hail` all count. A targeted `/hi` is answered by that bot. An untargeted `/hi` prefers the bot who just waved at you, otherwise the closest one.

This mod differs from in-built playerbot functionality because `AiPlayerbot.EnableGreet` functionality is  when one bot `/hi`s you, then that bot and everyone standing next to them ignore you for the rest of the session. They also will not `/hi` back unless you turn on `RandomBotEmote` which makes them do random talk as well. This may be disabled if running other [chat mods](https://github.com/DustinHendrickson/mod-ollama-chat).

Combat, flight, opposite faction, and your own group are skipped.

## Installation

```
1. Place the module under the `modules` directory of your Playerbots AzerothCore source.
2. Recompile ./acore.sh compiler all
3. Enable mod in the conf and restart worldserver
```

## Module Configuration

```
WellMet.Enable = 1
WellMet.PassByChance = 20
WellMet.PassByCooldown = 180
WellMet.ReplyChance = 90
WellMet.DisableInCombat = 1
```

Range is core trade distance (~11 yards). They only `/hi` when you are next to them, not from across the square.

| Option | Function |
| --- | --- |
| `WellMet.Enable` | Turns pass-by `/hi` and `/hi` back on or off. |
| `WellMet.PassByChance` | Percent chance a bot `/hi`s when they run into say range. `0` disables pass-by. |
| `WellMet.PassByCooldown` | Seconds before the same bot will `/hi` the same player again. |
| `WellMet.ReplyChance` | Percent chance a bot `/hi`s back when you `/hi` them. |
| `WellMet.DisableInCombat` | Do not `/hi` while the bot or the player is in combat. |

## License

This code and content is released under the [GNU AGPL v3](LICENSE).

## Credits

- AzerothCore: [repository](https://github.com/azerothcore) - [website](http://azerothcore.org/)
- AzerothCore (Playerbots fork): [repository](https://github.com/mod-playerbots/azerothcore-wotlk)
- Playerbots: [mod-playerbots](https://github.com/mod-playerbots/mod-playerbots)
