#include "outfits.h"

#include <stdlib.h>
#include <string.h>

#if !defined(__STDC_NO_ATOMICS__)
#include <stdatomic.h>
#endif

static const char *const OUTFIT_UUID_STRS[SM_OUTFIT_COUNT] = {
    "acc63e3d-29cf-4f4b-a515-d126d03746fa", /* Face 1 */
    "0fb22fe3-4fea-459a-a2b5-a226e9f7dcfb", /* Face 2 */
    "c958bad6-6a20-4526-829f-397e62f421f5", /* Face 3 */
    "cc273e37-4ba8-498e-ac5e-3497403c7fe2", /* Face 4 */
    "121bd328-4d24-4398-b35e-4d5e87842df3", /* Face 5 */
    "0c6a7c26-3dc6-442d-ab3b-b74cbf402786", /* Face 6 */
    "cd531ca0-f650-41b1-b739-a735096e798f", /* Face 7 */
    "f2aa9bab-e2be-45d8-918d-ae6955aba7d4", /* Face 8 */
    "205a9e7d-f55a-412f-ad21-2889e1ee4111", /* Face 9 */
    "989cec9b-e03e-4e17-9812-bfc381028c40", /* Face 10 */
    "ae6ed023-cf3b-4926-8d8d-722dc302815b", /* Face 11 */
    "a47e35d6-a1fe-4274-a080-9ea71134679a", /* Hair None */
    "6e95d31c-36b9-4bb6-ad8f-bad5edce9632", /* Hair Mechanic */
    "c429607b-4386-4058-982f-0dab6f210439", /* Hair Hawk */
    "da891f94-15f0-40db-b34d-ed2a07d2e3b3", /* Hair Uppercut */
    "cdfa114a-bb70-43df-851e-e4ec93eae9d2", /* Hair Hinge */
    "b40fa7ab-19d7-4c2b-88ca-f7bea496f7df", /* Hair Samurai */
    "87b7d156-8b83-4612-9cb1-93b768de8dc1", /* Hair Army */
    "8b0b067e-858d-40ee-90f9-ddc527909312", /* Hair Natural */
    "296ffd04-d3ff-449b-a079-386675a6faa3", /* Hair Princess */
    "1eee6fc1-e031-49af-b91f-c38d99e6851e", /* Hair Bob */
    "3b7a0ce5-0a99-4df4-80e7-b1967f51dd7b", /* Hair Sidebang */
    "557ce0a0-1974-43b3-b29e-848a2b2d3f0b", /* Hair Waffle */
    "d632bba9-ae79-440f-a59d-763d24ee42cd", /* Hair Bun */
    "f778a483-9231-41de-a0e2-0115509c1a02", /* Hair Cornrows */
    "3e0e3926-7d8f-41b1-a149-b3c64706fd44", /* Beard Classic */
    "3a12115c-d9ee-460e-93c4-4eb5ed96ac86", /* Beard Baguette */
    "689bad89-e783-408f-a043-faf8e43fb119", /* Beard Scarf */
    "1d58f488-4944-4ce2-8efa-0759df4a3206", /* Beard Duckietail */
    "923ea632-61c5-4926-997c-b5a1e7f0f68f", /* Beard Continental */
    "3b5f22bb-4b2d-4e52-a4b9-64d83ab03220", /* Beard Lumberjack */
    "424890fc-934b-4434-a16a-e5e9a042e592", /* Beard Fatwalrus */
    "fbb96932-a443-4bd1-a163-400814677a3d", /* Beard Piston */
    "a2600104-1c18-47cf-886e-d52c116b4ebb", /* Beard Handlebar */
    "02e18f86-0de5-4a8f-9ea8-017ba9da35c4", /* Beard Schnitzel */
    "6e574c6b-f061-4ebf-99a3-6eebf2096fb1", /* Beard Kingbeard */
    "75d70a67-5193-48e7-a811-902d1faac0e3", /* Beard Bearing */
    "fb2a87e2-5316-40e0-b16f-f3d0760ea063", /* Beard Villain */
    "661cf3bd-f0a7-4609-a5fe-a90412726338", /* Beard Gentlemen */
    "4fd6672e-27b6-42c6-8ba6-60837087a641", /* Torso None */
    "47ee844c-0028-404d-9293-1b4f3df8a4ea", /* Crash Mechanic Jacket */
    "9778b063-26ff-456f-820b-2a47e85e5a68", /* Applicator Jacket */
    "8fd35b59-b4d5-4378-adf7-44f02d9abd33", /* Automotive Jacket */
    "aa987d10-92d7-49ae-b09d-f6853e31d1da", /* Delivery Jacket */
    "a4ff886c-bfff-4b80-a916-70f5909afe02", /* Demolition Jacket */
    "a03db277-9c10-4f75-a5ea-f2f9b24dde9e", /* Lumberjack Jacket */
    "f2c0c91f-4547-416e-b037-f56a8f04368c", /* Farmer Jacket */
    "f5896dde-b3c9-4699-bf70-c9dfbded8c32", /* Engineer Jacket */
    "0de3a02c-8aaa-4fb1-8ff6-a7519cc9c839", /* Painter Jacket */
    "325ab02a-f316-410f-8e80-ceec4d3b987a", /* Golf Jacket */
    "2dc14c75-c359-40e6-b11f-93cdc36c611a", /* Farmhand Jacket */
    "915a8a36-3bbc-427e-ae00-4954208053b9", /* Technician Jacket */
    "fb53eba5-8183-4a44-91fb-df38e5694cce", /* Tuxedo Jacket */
    "f18fb8f9-57aa-488f-a4b9-4472977ed385", /* Bearing T-Shirt */
    "32ae4da2-b41c-4d7a-9a46-151fa8fdaef5", /* Seat T-Shirt */
    "bce9f168-e972-4364-b3c6-22f014b3cc1a", /* Scrap Muffin T-Shirt */
    "32afd4e5-fe9a-4b43-83ac-610647a90013", /* Control Freak T-Shirt */
    "d5cdc0d0-30ff-49d4-adac-e0342caf75be", /* Need Lift T-Shirt */
    "de3abc13-31ea-42bc-93cc-3e2a24f306cd", /* Axolot T-Shirt */
    "5b5dbb48-d6dc-4866-bbb9-5771984bedd8", /* Sensitive T-Shirt */
    "de94b7cd-3070-41c0-bb03-d99de71d38ac", /* Totebot Moon T-Shirt */
    "f17d12a7-071b-4fc1-b16d-f4bbfeac8ae8", /* Team Tomato T-Shirt */
    "8b4e2978-02e8-4cd1-ab96-a9b151897e9d", /* Team Banana T-Shirt */
    "9b3da27a-9c60-4577-9878-eb2b5fb8eaf9", /* Team Broccoli T-Shirt */
    "882d65f2-b9b1-4805-ae1c-9cd7d20e38ec", /* Team Blueberry T-Shirt */
    "f9571933-d116-4974-a870-de174c8a9138", /* Connections T-Shirt */
    "d63dbfef-0b6c-44e4-9ac8-32788b8467a7", /* Playing Wrong T-Shirt */
    "77e9bb3b-e99e-4c02-86fe-d92d0550029e", /* Quack T-Shirt */
    "b970dc1e-64eb-4444-b438-bb05bf213f7a", /* Company T-Shirt */
    "ce977a4d-2cd3-4a0f-93ac-27add8156334", /* Totem T-Shirt */
    "d6570900-30d7-4b1f-af27-d57375ab07aa", /* Totebot Pattern T-Shirt */
    "3534077b-ab28-446b-b875-63af2819e4cf", /* Logical T-Shirt */
    "8ac0f0ce-8627-43cd-a25f-a44fd9cbe498", /* Woc Love T-Shirt */
    "39325df6-fcb8-42b3-9dd9-94be00a53748", /* Pizza Burger T-Shirt */
    "d5a20cbc-7dd8-447d-9321-4262c1133aaa", /* Carrot Pattern T-Shirt */
    "73fbbd12-fbca-4da5-92a4-802624002054", /* Corn Pattern T-Shirt */
    "f01e782b-1619-4b28-ad94-0940dfcc9b1e", /* Gas T-Shirt */
    "420ea3ba-f09b-44ce-9e4c-7040ef057a0c", /* Stuntman Jacket */
    "0c377cef-8c93-421a-8715-7366229830ab", /* Miner Jacket */
    "0e820ab3-3363-420a-ba79-ffad22cd0e05", /* Tactical Jacket */
    "26ea8bfc-3e79-4eb2-9ee0-ad1c59373c7b", /* Woc Jacket */
    "5eb99d5e-eae5-43a9-aec2-443ed3609cc6", /* Scrapper Jacket */
    "ab442ca9-b6e8-4d7c-9044-9e9e6062a3ac", /* Dekotora Jacket */
    "193bf6c4-2aa1-490c-8122-a8a1a1171813", /* Rescue Man Jacket */
    "8a16f5b7-7413-4e92-8454-720c0eed45bf", /* Wide Stripe Shirt */
    "f5f95c53-2b2c-4af3-98fe-328c2c65910f", /* Clam Shirt */
    "800610e8-4a4c-453b-989e-886fa5d10e45", /* Thin Stripe Shirt */
    "808fc1ea-1205-41f3-88b8-4f08036bd587", /* Purple Square Shirt */
    "14e5317d-8e3f-44d1-b8fd-1dd70f0bc5c8", /* Fluffy Cloud Shirt */
    "10d5feda-2baf-444d-baa6-76d952e31f2f", /* Logic Shirt */
    "620a7ba4-ae9d-43d1-95bb-b0656eb4a368", /* Teal Square Shirt */
    "1d5a2bd4-626c-4636-9cae-a68788bf964a", /* Flame Shirt */
    "c7ea0ea1-e55f-4d27-8b4b-efad3eb6d16a", /* Vacation Shirt */
    "5af09c1b-413c-4f23-a28a-e49521c13bec", /* Cowboy Shirt */
    "551eb70f-244c-4bb4-844c-b2f4ce11cb43", /* Wow T-Shirt */
    "3a2fa1bb-006c-4e35-a24e-a81cd296dfa4", /* Rock T-Shirt */
    "7cb6b060-d80a-473f-ab40-b260a34637d4", /* Fantastic T-Shirt */
    "873a86fb-bbcb-4e72-bb79-0b8805a8700b", /* Team Chili Sweater */
    "66cb6bb3-5e62-42ef-a8c1-21366b58d62e", /* Walletbuster Sweater */
    "bb639dcf-69fd-41ea-a16c-0448876b341f", /* Baby Woc Sweater */
    "5ec489af-8e54-4670-a9a9-42f346e9b26b", /* Cablebot Sweater */
    "d8d103d1-7bb3-4d73-8396-c90fbbaf5bd6", /* Brilliant Rider Sweater */
    "3819e7b1-8f43-4456-909c-ddf248f061a7", /* Axolot Sweater */
    "a2241fea-8cbf-421d-a6a5-29fb9fb628bd", /* Camo Sweater */
    "6101a225-030c-4b94-b243-ab6479e31007", /* Old School Sweater */
    "eca99152-dd65-49c0-a628-b607c1d1365a", /* Pizza Burger Sweater */
    "1f23014f-3e48-4ef0-bb29-ecbfd66b145f", /* Warehouse Sweater */
    "943fd392-2823-40e2-b659-578e6207b50f", /* Runaway Creation Sweater */
    "8c1eeca6-007c-4669-92f3-0c5dcbf9a5c2", /* FPS Sweater */
    "0b678dd4-ee18-49d7-8617-6506142fcb1d", /* Space Hiker Jacket */
    "c24f072a-fd74-4fe3-9897-8a69e953fe1f", /* Duck Jacket */
    "e50b3ceb-aa46-4f3e-8343-f28b6cbe34d0", /* Mechanic Jacket */
    "b9983456-af44-4d00-a7db-a348ea512b25", /* Welder Jacket */
    "afe61fa5-7083-411c-b2c0-5d24d9866f4b", /* Golden Mechanic Jacket */
    "01838c10-ecf8-4426-a61d-a955fa5bab4e", /* Logic Master Jacket */
    "6e17d7aa-88a5-4df9-a62a-b6ce1fd61c41", /* Glowbug Jacket */
    "68500ade-1a22-46ca-af6e-ec70caf67b09", /* Gloves None */
    "30fd5d33-44f2-46c3-9cbd-b7d86c3ff198", /* Mechanic Gloves */
    "9dbfa9f8-8b6c-4ad8-8961-439c12f4912a", /* Crash Mechanic Gloves */
    "ecdf2659-3a13-4296-98d9-2bd469daea8e", /* Applicator Gloves */
    "bc253f7e-bd45-4dde-b663-30d9353cfa73", /* Automotive Gloves */
    "454a36e7-faa2-4177-ae88-ceb2e110f201", /* Delivery Gloves */
    "cc0ec2c3-6974-4eb0-8fa7-d59b74756e11", /* Demolition Gloves */
    "6bf46d8f-a8e9-4fb9-81d1-ea067318894a", /* Lumberjack Gloves */
    "7b0295df-7178-4ccb-a44d-f34d6b792c57", /* Farmer Gloves */
    "ce970a0e-4e3c-4473-9717-5e501b4aed76", /* Engineer Gloves */
    "e3572845-2e0b-40ec-a2c1-3f69aadb99ac", /* Painter Gloves */
    "87f5ccf1-0813-4a52-93ef-d6fd37cb2dec", /* Golf Gloves */
    "6c65f00b-4663-444a-8f56-12a6fdfef350", /* Farmhand Gloves */
    "5a05ccb7-dd1c-49c5-949c-45f63882fbb6", /* Technician Gloves */
    "e978338a-0a49-4a25-aadb-fe38e57daf43", /* Tuxedo Gloves */
    "6413e3f6-1eb9-4bf4-8c17-88f32e31f458", /* Stuntman Gloves */
    "5810f6aa-d20d-40a2-9d78-878e32e237b0", /* Miner Gloves */
    "c5a0d89a-06ef-4ff7-875d-0407c8832a85", /* Tactical Gloves */
    "cc8af283-9b55-4c41-87fd-615992d5a117", /* Woc Gloves */
    "61a50e7c-c454-4b0c-b32c-b322eb3f6ab1", /* Scrapper Gloves */
    "d2d22576-7aa9-481d-8ae7-6a98f2673e74", /* Dekotora Gloves */
    "56389d13-3d86-4f7d-9e53-a23c663471c2", /* Rescue Man Gloves */
    "fe616e8f-77ba-4044-aae0-decba5891f39", /* Welder Gloves */
    "1c62877a-2fd6-411e-a0a2-a8a3ab123a41", /* Golden Mechanic Gloves */
    "129c3452-4a5f-4b67-8c5f-dc13df551816", /* Space Hiker Gloves */
    "8fd10e09-6f48-4f6b-9fcc-e82b56ab4111", /* Duck Gloves */
    "75088898-a90f-4bed-a7d2-9cd8ea928d73", /* Logic Master Gloves */
    "d9ca797d-2bc0-4fc1-ac6e-8fb6c3a19fbe", /* Glowbug Gloves */
    "3f07f523-79b6-4020-884e-fa816d5ffbf0", /* Shoes None */
    "ddac9cbf-422c-4523-97dd-3503d54d4628", /* Mechanic Shoes */
    "6dd931e7-29c4-4b33-a14b-b4916c64f05d", /* Crash Mechanic Shoes */
    "583ba7e5-edbe-48e2-9ae5-fa939e7d1769", /* Applicator Shoes */
    "01b0634c-4294-4aa6-adf5-4e653ad6a782", /* Automotive Shoes */
    "e192f135-21a2-4277-97ae-66693988797e", /* Delivery Shoes */
    "8ade4f22-4524-4399-8ab2-7e6d3a1a7fbd", /* Demolition Shoes */
    "aa940318-ccff-4b77-916e-4d9c8eb330cc", /* Lumberjack Shoes */
    "78062d2a-1600-4144-80b6-435560cc0df6", /* Farmer Shoes */
    "91136fa2-0484-48ce-9109-d5680b138393", /* Engineer Shoes */
    "ef4d8dab-9bec-4d57-ad75-7102bdabd385", /* Painter Shoes */
    "6f864131-3d63-459a-a452-4033257400f0", /* Golf Shoes */
    "ed4defaf-a4d0-40e0-ad2b-915d67b0224b", /* Farmhand Shoes */
    "8de62bd5-c7b3-4b2c-8d30-f986dff5ef70", /* Technician Shoes */
    "d368493a-97da-4158-8794-96f2b7f44831", /* Tuxedo Shoes */
    "000487f4-7843-4f0a-8052-ff79f2072d1d", /* Stuntman Shoes */
    "5d334138-ecf9-46f2-aaf3-202cbe6fb8b2", /* Miner Shoes */
    "e5df8a34-2631-4474-b4d9-efe3859af17a", /* Tactical Shoes */
    "818a4485-68f2-4a97-91b1-845ec70c6985", /* Woc Shoes */
    "465ef85e-47be-472e-aa72-25b4c870d305", /* Scrapper Shoes */
    "dc772b19-77a6-4cab-862e-d04fad56b50e", /* Dekotora Shoes */
    "77f8e98c-0ea8-407a-b522-b7aecff9a3d0", /* Rescue Man Shoes */
    "524cbf89-b045-47ae-bdec-b86f31db5142", /* Welder Shoes */
    "aece23b0-d692-4a15-ba4f-ac19386645df", /* Golden Mechanic Shoes */
    "8c138432-d894-4d87-aff6-b84a8d7bc121", /* Space Hiker Shoes */
    "c092af11-1ee1-49b9-8dc3-0ba3a9aeeb5c", /* Duck Shoes */
    "0da6dd76-ac7b-441c-bf57-549cebf31362", /* Logic Master Shoes */
    "1dce2803-b126-425a-a047-061d3a70f499", /* Glowbug Shoes */
    "64de6298-cbad-4393-84d2-e659a2abf4ef", /* Legs None */
    "3351aec3-5664-4c68-b94e-8990f9d67685", /* Mechanic Pants */
    "4eec76c1-5b84-4940-8814-afd113d2d63f", /* Crash Mechanic Pants */
    "9293d50d-4a60-4e5d-9712-33d04a5fbea2", /* Applicator Pants */
    "cf9470ae-5fed-442f-9da2-573f1358c73c", /* Automotive Pants */
    "4aa28989-df88-462a-bead-1f7d976a1028", /* Delivery Pants */
    "8151e8a4-bf6a-4a88-ae2c-b2f986ce7f90", /* Demolition Pants */
    "6c31a4ba-5571-4258-a4c2-81c243f9bbd5", /* Lumberjack Pants */
    "4ed054a2-e354-4624-acd6-686b33d414a7", /* Farmer Pants */
    "7d7b8545-c765-4b65-8770-714d1f19551f", /* Engineer Pants */
    "173bc4fd-405a-4d55-8158-b0768de0ced3", /* Painter Pants */
    "6ed381c7-df16-4407-8fec-056b5534757f", /* Golf Pants */
    "b8220512-ea42-43c4-87a4-65bce36db395", /* Farmhand Pants */
    "18fdfb7c-42ae-463c-8ee5-d2ce271c3ec8", /* Technician Pants */
    "b8f6403d-ce51-4c55-9635-eb878f7f2aac", /* Tuxedo Pants */
    "472dcc0f-64c2-493a-abdf-39c3a5f4133f", /* Stuntman Pants */
    "d6a28ec6-d044-41dd-880c-6edd00d18cc3", /* Miner Pants */
    "3c73faa0-a0c5-4404-ab7d-5d5a09ea5c51", /* Tactical Pants */
    "2971e6a7-dd15-453e-a433-3adc41993f5c", /* Woc Pants */
    "236aeca5-d247-45d0-9f52-8a8d68f80f4f", /* Scrapper Pants */
    "f866cbdb-d469-4a8e-8b83-d9c94bd27e5e", /* Dekotora Pants */
    "56304985-df6f-470f-8885-b098af9683d8", /* Rescue Man Pants */
    "a45d1134-b419-4e81-b605-0d23abf9f90f", /* Welder Pants */
    "5f6e028a-ed28-4624-8e85-f6fa66e592f6", /* Golden Mechanic Pants */
    "cf477b02-5f1a-458f-b311-701f384d5493", /* Space Hiker Pants */
    "0953c2b8-8dd4-44d7-b1ca-458a74f0dbd9", /* Duck Pants */
    "623c821b-0231-4259-bc1d-b07d54b6bb5c", /* Logic Master Pants */
    "ac83963e-75bc-4a80-aec4-b2ceba65e732", /* Glowbug Pants */
    "63484a78-7869-485f-b957-ba750391df19", /* Hat None */
    "be0e65e5-a2e6-41ef-94d3-f8d4ac2f304e", /* Applicator Hat */
    "46861beb-3adb-4ddb-92f7-0ef24716caa0", /* Automotive Hat */
    "5537aa76-7118-4a19-80fa-67ae4ad0a30e", /* Delivery Hat */
    "397b1280-672d-48d0-831d-ffe2ac5c3a58", /* Demolition Hat */
    "b1e6c5ce-3882-4242-83ad-6f5af940d9f1", /* Lumberjack Hat */
    "9baebeb4-95dc-4ee6-a1fd-c44cc67ced04", /* Farmer Hat */
    "8f0a036c-cda5-4b3b-aceb-0b4365ba60c9", /* Engineer Hat */
    "03efc1c8-fa65-49d0-a9a3-65195418c560", /* Painter Hat */
    "e60f8e5a-5661-412d-b613-05ab1163b7e2", /* Golf Hat */
    "66dac4fd-e8c1-460a-96e1-9ebc637dd1e3", /* Farmhand Hat */
    "803b41c1-a6f9-475c-953d-dd78c5ae99c4", /* Technician Hat */
    "f6a7371e-eed9-44e9-a05a-1b7c0e178bd3", /* Tuxedo Hat */
    "6d8ecd00-0b01-48e9-900a-e222d3933515", /* Stuntman Helmet */
    "92c83e5b-d277-46b7-9e62-e5e3d0abba5b", /* Miner Hat */
    "bcd66922-02e5-457c-ab40-5d8854fef80f", /* Tactical Hat */
    "7a616a77-2c3f-4910-a6d9-adbea26a0408", /* Woc Hat */
    "5476b4ca-d9b4-4667-9113-f5892e552c16", /* Scrapper Hat */
    "142ee54a-d0d9-42ff-b738-c8e22c7433c5", /* Dekotora Hat */
    "9af8aaa9-a7a6-49c7-a76f-3ac8502c4531", /* Rescue Man Hat */
    "be29a91b-d96d-458d-a986-94d4013ae8c6", /* Welder Hat */
    "892ea60f-6e7c-4c9d-b4c2-0655b04fa61f", /* Space Hiker Hat */
    "0e746cfc-def3-40a1-8150-831a44940e28", /* Duck Hat */
    "b8c112eb-f317-43da-9846-0e4f411b9ff6", /* Logic Master Hat */
    "befa95e0-ba65-405f-848b-34e6bba08df8", /* Glowbug Hat */
    "3ad8fb46-cd26-4770-b928-790060b219d8", /* Mechanic Backpack */
    "d4007071-37e9-4003-82f5-708c6262c7a2", /* Crash Mechanic Backpack */
    "05553c50-bb4a-42bf-ae5e-ebd1b2412656", /* Applicator Backpack */
    "d94f4713-dc51-4171-9e52-6b2a7de911c3", /* Automotive Backpack */
    "e9f59ab5-d89f-4a5b-9153-8a21f244f362", /* Delivery Backpack */
    "d411a346-c766-473d-9c95-34a2d281c209", /* Demolition Backpack */
    "8fa65b25-7ac9-4bb7-b9f9-6e2b7d43f916", /* Lumberjack Backpack */
    "c4409a02-2a78-472e-bf3c-17f8e8e0445b", /* Engineer Backpack */
    "4a0ca19d-50d5-416b-8137-0e827864354f", /* Painter Backpack */
    "c5044352-27a6-4bdc-a174-37018baa2332", /* Golf Backpack */
    "e5ba292b-1772-463f-8010-b97c48bc9298", /* Technician Backpack */
    "7ea91f3c-bf9b-42b6-b19b-3e8cd112c205", /* Stuntman Backpack */
    "3ea882a5-2f64-4a50-9829-21e810876023", /* Miner Backpack */
    "b850f437-3d7d-411a-a9dc-826d1e6cdd6c", /* Tactical Backpack */
    "71eccd0e-2d37-479f-8e9f-1005440b9f6f", /* Woc Backpack */
    "94f1f243-6f36-4cd7-9098-52849655a45d", /* Farmer Backpack */
    "d27d80ee-d502-4715-9ecb-bca94eaaf714", /* Farmhand Backpack */
    "2a3fc190-3fff-4099-acd3-3db1d9d1e813", /* Scrapper Backpack */
    "87908d87-d384-40e0-bc60-bdcc0092d480", /* Dekotora Backpack */
    "bc92b9e1-221a-48f6-9c7b-a56c5856c4ee", /* Rescue Man Backpack */
    "53756aed-7057-43b7-b2e9-c51dbe4ac840", /* Duck Backpack */
    "ce43b912-5ada-4a83-9130-83d2a97204a5", /* Tuxedo Backpack */
    "bb7fa6e2-a2d2-4fb3-863c-d38bd8b78025", /* Welder Backpack */
    "03f7f0de-23e4-4e6f-855d-108fe73347b2", /* Space Hiker Backpack */
    "6f63b847-9736-471a-a9cd-e66e6be91f53", /* Golden Mechanic Backpack */
    "234ee1fa-5335-46f4-a957-d3836884cc26", /* Logic Master Backpack */
    "bd3f32a2-edc1-4350-82c7-838694149174", /* Glowbug Backpack */
};

static uint8_t sorted_bytes[SM_OUTFIT_COUNT * SM_UUID_SIZE];

#if !defined(__STDC_NO_ATOMICS__)
static atomic_int init_state = 0; /* 0=uninit, 1=initializing, 2=ready */
#else
static int init_state = 0;
#endif

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void parse_uuid_unchecked(const char *s, uint8_t out[SM_UUID_SIZE]) {
    size_t bi = 0;
    for (size_t i = 0; s[i] != '\0' && bi < SM_UUID_SIZE; ) {
        if (s[i] == '-') {
            i++;
            continue;
        }
        int hi = hex_val(s[i++]);
        int lo = hex_val(s[i++]);
        out[bi++] = (uint8_t)((hi << 4) | lo);
    }
}

static int cmp_uuid(const void *a, const void *b) {
    return memcmp(a, b, SM_UUID_SIZE);
}

static void ensure_init(void) {
#if !defined(__STDC_NO_ATOMICS__)
    if (atomic_load_explicit(&init_state, memory_order_acquire) == 2) {
        return;
    }
    int expected = 0;
    if (atomic_compare_exchange_strong(&init_state, &expected, 1)) {
        for (size_t i = 0; i < SM_OUTFIT_COUNT; i++) {
            parse_uuid_unchecked(OUTFIT_UUID_STRS[i], &sorted_bytes[i * SM_UUID_SIZE]);
        }
        qsort(sorted_bytes, SM_OUTFIT_COUNT, SM_UUID_SIZE, cmp_uuid);
        atomic_store_explicit(&init_state, 2, memory_order_release);
        return;
    }
    while (atomic_load_explicit(&init_state, memory_order_acquire) != 2) {
        /* spin briefly */
    }
#else
    if (init_state == 2) return;
    for (size_t i = 0; i < SM_OUTFIT_COUNT; i++) {
        parse_uuid_unchecked(OUTFIT_UUID_STRS[i], &sorted_bytes[i * SM_UUID_SIZE]);
    }
    qsort(sorted_bytes, SM_OUTFIT_COUNT, SM_UUID_SIZE, cmp_uuid);
    init_state = 2;
#endif
}

const uint8_t *sm_outfits_sorted_bytes(void) {
    ensure_init();
    return sorted_bytes;
}

int sm_outfits_find(const uint8_t uuid[SM_UUID_SIZE]) {
    ensure_init();
    int lo = 0;
    int hi = (int)SM_OUTFIT_COUNT - 1;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        int c = memcmp(uuid, &sorted_bytes[(size_t)mid * SM_UUID_SIZE], SM_UUID_SIZE);
        if (c == 0) return mid;
        if (c < 0) hi = mid - 1;
        else lo = mid + 1;
    }
    return -1;
}
