// Event loop, run explicite, stop, pas de closures mJS, état via args




























































































/** @ignore */
type Lit = undefined | null | {};





export interface Subscription {
    // Cancel empêche les events suivants de cet abonnement




    cancel(): void;
}





export type Contract<Item = undefined> = symbol & { "__tag__": "contract" };
// Type nominal, __tag__ inexistant au runtime

// Callback reçoit subscription/item, array retour réassigne état







export type Callback<Item, Args extends Lit[]> = (subscription: Subscription, item: Item, ...args: Args) => Args | undefined | void;








export function subscribe<Item, Args extends Lit[]>(contract: Contract<Item>, callback: Callback<Item, Args>, ...args: Args): Subscription;
// Run bloque jusqu'à stop, potentiellement indéfiniment



export function run(): void | never;




export function stop(): void;

// Mode oneshot/periodic, intervalle en ms





export function timer(mode: "oneshot" | "periodic", interval: number): Contract;





export declare class Queue<T> {




    input: Contract<T>;





    send(message: T): void;
}

// Longueur définit capacité queue




export function queue<T>(length: number): Queue<T>;
